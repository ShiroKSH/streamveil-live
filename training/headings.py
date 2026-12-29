"""Fit conservative OCR aliases from rendered public headings. No values or screen access."""
from argparse import ArgumentParser
from collections import Counter, defaultdict
from functools import lru_cache
import json
from pathlib import Path
import cv2
import numpy as np
import onnxruntime as rt
from PIL import Image, ImageDraw, ImageFont
import yaml

from alphabet import symbol

TITLES = {
    'SV_PASSWORD': ['Password', 'Passcode', 'Verification code', 'One-time code', 'Security code',
                    'Recovery code', 'Backup code', 'Login code', 'Пароль', 'Пин-код', 'Код подтверждения',
                    'Одноразовый код', 'Код из СМС', 'Код для входа', 'Код безопасности', 'Резервный код'],
    'SV_KEYS': ['Stream key', 'Private key', 'API token', 'API key', 'Access token', 'Refresh token',
                'Client secret', 'Secret key', 'Bot token', 'Ключ трансляции', 'Ключ потока', 'Ключ стрима',
                'Ключ эфира', 'Ключ API', 'Токен доступа', 'Секретный ключ', 'Токен бота'],
    'SV_IP': ['IP address', 'Server IP', 'Public IP', 'IP-адрес', 'Адрес сети', 'Внешний IP'],
    'SV_EMAIL': ['Email', 'Электронная почта', 'Адрес почты', 'Электронный адрес'],
    'SV_PHONE': ['Phone number', 'Telephone', 'Mobile phone', 'Телефон', 'Мобильный'],
    'SV_NUMBERS': ['Card number', 'Account number', 'Номер карты', 'Банковская карта', 'Номер счёта'],
    'SV_IDENTITY': ['Username', 'Full name', 'Date of birth', 'Passport number', 'Home address',
                    'Delivery address', 'Mailing address', 'Имя пользователя', 'Фамилия', 'Дата рождения',
                    'Адрес регистрации', 'Адрес проживания', 'Номер паспорта', 'Номер документа'],
    'plain': ['Stream preview', 'Status', 'Stream title', 'Stream info', 'Shortcuts', 'Hot keys',
              'Press key', 'Show on stream', 'Stream deck', 'Stream settings', 'System keys', 'Keyboard',
              'Replay buffer', 'Settings', 'Home screen', 'Access denied', 'Audio sources', 'Member since',
              'Current scene', 'Chat messages', 'Game capture', 'Camera', 'Network', 'Start recording',
              'Display capture', 'Live events', 'Channel name', 'High quality', 'Countdown', 'Followers',
              'Subscribers', 'Active filters', 'Desktop audio', 'Full screen', 'Verification failed',
              'Order number', 'Card game', 'Car number', 'Game number', 'Phone case', 'API docs',
              'Фильтры', 'Панель трансляции', 'Настройки эфира', 'Конец трансляции', 'Начало стрима',
              'Чат трансляции', 'Название стрима', 'Доступ к чату', 'Номер сцены', 'Выбор карты',
              'Внешний вид', 'Режим стримера', 'Параметры', 'Захват экрана', 'Видеокарта',
              'Горячие клавиши', 'Запись экрана', 'Качество видео', 'Режим паузы', 'Скорость сети',
              'Текущая сцена', 'Микрофон', 'Обновление', 'Номер заказа', 'Номер сборки', 'Имя канала']
}
FACES = ('arial', 'tahoma', 'consola', 'verdana', 'calibri', 'segoeui', 'arialbd',
         'ariali', 'calibril', 'corbel', 'lucon', 'Candara')
BATCH = 32


def fold(text):
    return ''.join(chr(symbol(c)) for c in text if chr(symbol(c)).isalnum())


@lru_cache(maxsize=256)
def font(path, size):
    return ImageFont.truetype(str(path), size)


def variant(path, text, rng):
    face = font(path/(rng.choice(FACES)+'.ttf'), int(rng.integers(11, 29)))
    text = rng.choice((text, text.upper(), text.lower()))
    fg, bg = int(rng.integers(153, 256)), int(rng.integers(0, 76))
    if rng.random() < .5:
        fg, bg = bg, fg
    l, t, r, b = face.getbbox(text)
    margin = max(2, round((b-t)*rng.uniform(.13, .52)))
    page = Image.new('L', (r-l+2*margin, b-t+2*margin), bg)
    ImageDraw.Draw(page).text((margin-l, margin-t), text, fill=fg, font=face)
    small = cv2.resize(np.asarray(page), None, fx=rng.uniform(.51,.91), fy=rng.uniform(.51,.91),
                       interpolation=cv2.INTER_AREA)
    width = min(320, round(48*small.shape[1]/small.shape[0]))
    result = np.zeros((48, 320), np.float32)
    result[:, :width] = cv2.resize(small, (width, 48)).astype('f')/127.5 - 1
    return result


def classifier(path):
    options = rt.SessionOptions()
    options.log_severity_level = 3
    options.enable_mem_pattern = False
    options.intra_op_num_threads = 2
    options.add_session_config_entry('session.disable_cpu_ep_fallback', '1')
    options.add_free_dimension_override_by_name('DynamicDimension.0', BATCH)
    options.add_free_dimension_override_by_name('DynamicDimension.1', 320)
    return rt.InferenceSession(str(path), options, providers=['DmlExecutionProvider'])


def spellings(root, fonts, repeat):
    labels = yaml.safe_load((root/'read-inference.yml').read_text(encoding='utf-8'))['PostProcess']['character_dict']
    alphabet = np.asarray([0, *map(symbol, labels), 32])
    reader = classifier(root/'read.onnx')
    rng = np.random.default_rng(952)
    cv2.setNumThreads(1)
    results = {}
    terms = [word for group in TITLES.values() for word in group]
    for i, word in enumerate(terms):
        counts = Counter()
        for j in range(0, repeat, BATCH):
            images = np.stack([variant(fonts, word, rng) for _ in range(BATCH)])
            scores = reader.run(None, {'x':np.repeat(images[:, None], 3, 1)})[0]
            for row in scores.argmax(2):
                use = (row != 0) & (row != np.r_[-1, row[:-1]])
                observed = ''.join(chr(c) for c in alphabet[row[use]] if chr(c).isalnum())
                counts[observed] += 1
        results[word] = counts
        if (i+1) % 16 == 0:
            print('Headings', i+1, 'of', len(terms), flush=True)
    return results


def one_edit(a, b):
    if 'rn' in b and a == b.replace('rn', 'm'):
        return True
    if len(a)==len(b):
        return sum(x!=y for x,y in zip(a,b))==1
    if len(b)>len(a):
        a,b = b,a
    return len(a)-len(b)==1 and any(a[:i]+a[i+1:]==b for i in range(len(a)))


def fit(counts, path):
    forbidden = {fold(term) for words in TITLES.values() for term in words}
    forbidden.update(('aplkey', 'apltoken', 'aplsecret'))
    negatives = {s for term in TITLES['plain'] for s in counts[term]}
    candidates = defaultdict(Counter)
    for group, terms in TITLES.items():
        if group == 'plain':
            continue
        for word in terms:
            name = fold(word)
            for s, n in counts[word].items():
                if not s.isascii() or not s.isalnum():
                    continue
                if len(s)<7 or s in forbidden or s[0].isdigit() or not one_edit(s,name):
                    continue
                if any(other.startswith(s) for other in negatives):
                    continue
                candidates[s][group] += n
    selected = sorted((s, next(iter(c))) for s,c in candidates.items() if len(c)==1 and sum(c.values())>=4)
    if not selected:
        raise ValueError('No reliable field variants')
    print(sum(sum(c.values()) for c in counts.values()), 'training views, retained aliases', len(selected))
    with path.open('w', encoding='ascii', newline='\n') as out:
        out.write('#pragma once\n\n// Recurrent OCR errors on synthetic field headings. Prefix matches only.\n')
        out.write('static const struct { int kind; const char *name; } sv_variants[] = {\n')
        for s, group in selected:
            out.write('    {'+group+', "'+s+'"},\n')
        out.write('};\n')


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('counts', type=Path)
    parser.add_argument('header', type=Path)
    parser.add_argument('--fonts', type=Path, default=Path('C:/Windows/Fonts'))
    args = parser.parse_args()
    if not args.counts.exists():
        stats = spellings(args.corpus, args.fonts, 768)
        args.counts.write_text(json.dumps(stats), encoding='ascii')
    fit(json.loads(args.counts.read_text(encoding='ascii')), args.header)
