"""Fine-tune a small dense blood detector with a separate frame-level score."""
from argparse import ArgumentParser
from pathlib import Path
import time
import numpy as np
import torch
from torch import nn
from torch.nn import functional as F
from torchvision.models import mobilenet_v3_small

from blood_data import dataset, W, H, S


class Blood(nn.Module):
    def __init__(self, base):
        super().__init__()
        mobile = mobilenet_v3_small()
        mobile.load_state_dict(torch.load(base, weights_only=True, map_location="cpu"))
        self.local = mobile.features[:4]
        self.middle = mobile.features[4:9]
        self.deep = mobile.features[9:12]
        self.top = nn.Sequential(nn.Conv2d(96, 48, 1, bias=False), nn.BatchNorm2d(48), nn.ReLU())
        self.mix = nn.Sequential(nn.Conv2d(96, 48, 3, padding=1, bias=False), nn.BatchNorm2d(48), nn.ReLU())
        self.dense = nn.Sequential(nn.Conv2d(72, 32, 3, padding=1, bias=False), nn.BatchNorm2d(32), nn.ReLU(),
                                   nn.Conv2d(32, 1, 1))
        self.presence = nn.Sequential(nn.AdaptiveAvgPool2d(1), nn.Flatten(), nn.Dropout(.15), nn.Linear(96, 1))
        self.register_buffer("center", torch.tensor([.485, .456, .406]).reshape(1, 3, 1, 1))
        self.register_buffer("std", torch.tensor([.229, .224, .225]).reshape(1, 3, 1, 1))

    def forward(self, image):
        low = self.local((image - self.center) / self.std)
        mid = self.middle(low)
        high = self.deep(mid)
        coarse = F.interpolate(self.top(high), scale_factor=2, mode="nearest")
        refined = self.mix(torch.cat((coarse, mid), 1))
        dense = self.dense(torch.cat((F.interpolate(refined, scale_factor=2, mode="nearest"), low), 1))
        return torch.cat((self.presence(high), dense.flatten(1)), 1)


def batches(data, batch, augment):
    images, masks = data
    order = np.random.permutation(len(images)) if augment else np.arange(len(images))
    for start in range(0, len(images), batch):
        idx = order[start:start+batch]
        x = torch.from_numpy(images[idx]).to("cuda", non_blocking=True).permute(0, 3, 1, 2).float().div_(255)
        y = torch.from_numpy(masks[idx]).to("cuda", non_blocking=True).unsqueeze(1).float().div_(255)
        if augment:
            # Mix full-screen images and smaller embedded windows with matching masks.
            b = len(x)
            random = torch.rand((b, 10), device="cuda")
            scale = 1 + .55 * random[:, 0].square()
            dx = (random[:, 1] * 2 - 1) * (scale - 1)
            dy = (random[:, 2] * 2 - 1) * (scale - 1)
            flip = torch.where(random[:, 3] < .5, -1., 1.)
            zeros = torch.zeros_like(dx)
            theta = torch.stack((scale * flip, zeros, dx, zeros, scale, dy), 1).view(-1, 2, 3)
            background = random[:, 4, None, None, None] * .38
            gx = F.affine_grid(theta, x.shape, align_corners=False)
            x = F.grid_sample(x - background, gx, align_corners=False) + background
            gy = F.affine_grid(theta, y.shape, align_corners=False)
            y = F.grid_sample(y, gy, mode="nearest", align_corners=False)
            gain = random[:, 5:8, None, None] * .18 + .91
            exposure = random[:, 8, None, None, None] * .35 + .84
            x = ((x * gain) * exposure + .08 * (random[:, 9, None, None, None] - .5)).clamp_(0, 1)
        yield x.contiguous(memory_format=torch.channels_last), y.flatten(1)


def criterion(prediction, target):
    positive = target.amax(1)
    global_loss = F.binary_cross_entropy_with_logits(prediction[:, 0], positive)
    scores = prediction[:, 1:]
    probabilities = scores.sigmoid()
    error = (probabilities - target).abs()
    weight = (1 + 3 * target) * (.2 + error.detach())
    pixel_loss = (F.binary_cross_entropy_with_logits(scores, target, reduction="none") * weight).mean()
    overlap = 2 * (probabilities * target).sum(1)
    dice = 1 - (overlap + 1) / (probabilities.sum(1) + target.sum(1) + 1)
    return global_loss + 3 * pixel_loss + (dice * positive).mean()


@torch.no_grad()
def score(net, data, batch):
    net.eval()
    predictions, targets = [], []
    for x, y in batches(data, batch, False):
        predictions.append(net(x).sigmoid().cpu().numpy())
        targets.append(y.cpu().numpy() > .5)
    predictions, targets = np.concatenate(predictions), np.concatenate(targets)
    any_pixel = targets.any(axis=1)
    hot = predictions[:, 1:]
    prob = np.sqrt(predictions[:, 0] * hot.max(axis=1))
    return any_pixel, prob, hot, targets


def report(results, threshold):
    expected, scores, heat, target = results
    detected = scores >= threshold
    predicted = (heat >= .28) & detected[:, None]
    recall = np.sum(detected & expected) / expected.sum()
    fp = np.sum(detected & ~expected)
    cover = (predicted & target).sum() / target.sum()
    print(f"threshold {threshold:.4f}, negatives {fp}/{sum(~expected)}, "
          f"positives {np.sum(detected & expected)}/{sum(expected)}, covered cells {cover:.4f}", flush=True)
    return recall + .35 * cover


def main():
    parser = ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--epochs", type=int, default=18)
    parser.add_argument("--batch", type=int, default=96)
    parser.add_argument("--export", type=Path)
    args = parser.parse_args()
    root = args.corpus
    torch.manual_seed(322)
    np.random.seed(322)
    torch.set_num_threads(4)
    torch.backends.cudnn.allow_tf32 = True
    torch.set_float32_matmul_precision("high")
    print(torch.cuda.get_device_name(), flush=True)
    net = Blood(root / "initial.pth").to(device="cuda", memory_format=torch.channels_last)
    best = root / "blood-best.pt"
    if args.export:
        chosen = torch.load(best, weights_only=True, map_location="cpu")
        net.load_state_dict(chosen["weights"])
        print("Epoch", chosen["epoch"], "validation")
        report(score(net, dataset(root, "val"), args.batch), chosen["threshold"])
        print("Test")
        report(score(net, dataset(root, "test"), args.batch), chosen["threshold"])
        net.eval().cpu()
        torch.onnx.export(nn.Sequential(net, nn.Sigmoid()).eval(), torch.zeros(1, 3, H, W),
                          args.export, input_names=["frame"], output_names=["blood"],
                          opset_version=17, dynamo=False)
        return
    train, val = dataset(root, "train"), dataset(root, "val")
    negatives = np.load(root / "extra-images.npy", mmap_mode="r", allow_pickle=False)
    train = (np.concatenate((train[0], negatives)),
             np.concatenate((train[1], np.zeros((len(negatives), H//S, W//S), np.uint8))))
    backbone = [*net.local.parameters(), *net.middle.parameters(), *net.deep.parameters()]
    heads = [*net.top.parameters(), *net.mix.parameters(), *net.dense.parameters(), *net.presence.parameters()]
    opt = torch.optim.AdamW([{"params": backbone}, {"params": heads}], fused=True, weight_decay=.015)
    schedule = torch.optim.lr_scheduler.OneCycleLR(opt, [.0006, .0025], epochs=args.epochs,
                steps_per_epoch=(len(train[0]) + args.batch - 1)//args.batch, pct_start=.12)
    scaler = torch.amp.GradScaler("cuda")
    quality = -1
    for epoch in range(args.epochs):
        start = time.monotonic()
        net.train()
        losses = []
        for x, y in batches(train, args.batch, True):
            opt.zero_grad(set_to_none=True)
            with torch.autocast(device_type="cuda", dtype=torch.float16):
                logits = net(x)
                loss = criterion(logits.float(), y)
            scaler.scale(loss).backward()
            scaler.step(opt)
            scaler.update()
            schedule.step()
            losses.append(loss.detach())
        print("Epoch", epoch + 1, "loss", round(torch.stack(losses).mean().item(), 5),
              "seconds", round(time.monotonic() - start, 1), flush=True)
        results = score(net, val, args.batch)
        expected, scores, _, _ = results
        threshold = max(.7, float(np.quantile(scores[~expected], .995)))
        metric = report(results, threshold)
        if metric > quality:
            quality = metric
            torch.save(dict(weights=net.state_dict(), epoch=epoch + 1, threshold=threshold), best)
            print("Selected", epoch + 1, flush=True)


if __name__ == "__main__":
    main()
