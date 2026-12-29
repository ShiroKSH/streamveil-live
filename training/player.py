"""Train an optional context check on local MobileNet outputs. No frame or audio export."""
from argparse import ArgumentParser
from pathlib import Path

import numpy as np
import torch
from torch.nn import functional as F


def load(path):
    x = np.load(path, allow_pickle=False)
    if x.ndim != 2 or x.shape[1] != 1000 or len(x) < 32 or not np.isfinite(x).all():
        raise ValueError("Expected finite N by 1000 feature matrix")
    return torch.as_tensor(x, device="cuda", dtype=torch.float32)


def export(path, weights, threshold):
    raw = weights.copy()
    raw[-1] -= threshold
    unit = np.max(np.abs(raw)) / 32760
    packed = np.rint(raw / unit).astype(np.int16)
    with path.open("w", encoding="ascii", newline="\n") as out:
        out.write("#pragma once\n\n// Player context on MobileNet logits. Bias last.\n")
        out.write(f"static const float sv_player_unit = {unit:.9e}f;\n")
        out.write("static const short sv_player[1001] = {\n")
        for i in range(0, len(packed), 16):
            out.write("    " + ", ".join(map(str, packed[i:i+16])) + ",\n")
        out.write("};\n")
    return packed * unit


def fit(groups, steps=512, batch=4096):
    # Alternating clips form one class. Each optimizer step also samples unrelated images.
    x = torch.cat(groups)
    mean = x.mean(dim=0)
    scale = x.std(dim=0).clamp(min=1.)
    data = [(g - mean) / scale for g in groups]
    layer = torch.nn.Linear(1000, 1, device="cuda")
    optimizer = torch.optim.AdamW(layer.parameters(), lr=.003, weight_decay=.1)
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, steps, eta_min=.00005)
    labels = (torch.arange(batch, device="cuda") < batch//2).float()
    for _ in range(steps):
        parts = [g[torch.randint(len(g), (k,), device="cuda")]
                 for g, k in zip(data, (batch//4, batch//4, batch//2), strict=True)]
        features = torch.cat(parts)
        # Interpolate nearby appearances within each label and suppress single-feature shortcuts.
        pairs = features.view(2, batch//2, -1).roll(1, dims=1).view(batch, -1)
        features = torch.lerp(features, pairs, .32*torch.rand((batch, 1), device="cuda"))
        features = F.dropout(features + torch.randn_like(features)*.23, .42)
        estimate = layer(features).squeeze(1)
        loss = F.binary_cross_entropy_with_logits(estimate, labels) + .008*layer.weight.square().sum()
        optimizer.zero_grad(set_to_none=True)
        loss.backward()
        optimizer.step()
        schedule.step()
    weights = layer.weight.detach().flatten()/scale
    bias = layer.bias.detach() - weights.dot(mean)
    return torch.cat((weights, bias)).cpu().numpy()


def main():
    parser = ArgumentParser()
    parser.add_argument("gallery", type=Path)
    parser.add_argument("portrait", type=Path)
    parser.add_argument("controls", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    torch.manual_seed(8261)
    torch.backends.cuda.matmul.allow_tf32 = False
    print(torch.cuda.get_device_name())
    positive, vertical, ordinary = map(load, (args.gallery, args.portrait, args.controls))
    # All views of the same control photo must stay on the same side of this split.
    if len(ordinary) % 14:
        raise ValueError("Provide 14 context views per control")
    calibration = torch.arange(len(ordinary), device="cuda") // 14 % 5 == 0
    values = fit([positive, vertical, ordinary[~calibration]])
    control = ordinary[calibration].cpu().numpy()
    z = control @ values[:-1] + values[-1]
    threshold = max(0., float(np.quantile(z, .995)))
    packed = export(args.out, values, threshold)
    print("Margin", round(threshold, 3))
    for k, g in (("gallery fit", positive), ("portrait fit", vertical), ("controls calibration", ordinary[calibration])):
        scores = g.cpu().numpy() @ packed[:-1] + packed[-1]
        print(k, len(scores), int((scores > 0).sum()), np.round(np.percentile(scores, [0, 10, 50, 90, 100]), 3))


if __name__ == "__main__":
    main()
