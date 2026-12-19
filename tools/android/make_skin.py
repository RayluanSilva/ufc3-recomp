# UFC 3 touch skin: 4 columns x 6 rows of 320x320 cells (same cell geometry as the 2K15 skin: button disc centre
# (160,140) ring radius 110; stick knob radius 60 at (160,140); d-pad cross radius 148 at (160,160)).
# Drawn at 2x and scaled down for smooth edges.
import math, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops

S = 2                      # supersampling
C = 320 * S
F = 'C:/Windows/Fonts/'
GREEN, RED, BLUE, YELLOW = (108, 194, 74), (229, 83, 61), (59, 142, 222), (232, 194, 58)
GREY, PURPLE, ORANGE = (200, 204, 214), (160, 110, 230), (240, 140, 50)
WHITE = (255, 255, 255, 255)


def font(name, size):
    return ImageFont.truetype(F + name, size * S)


def P(*xy):
    return [v * S for v in xy]


def glow(layer, radius):
    return layer.filter(ImageFilter.GaussianBlur(radius * S))


def new():
    return Image.new('RGBA', (C, C), (0, 0, 0, 0))


def disc(color):
    img = new()
    ring = new()
    d = ImageDraw.Draw(ring)
    d.ellipse(P(50, 30, 270, 250), outline=color + (255,), width=7 * S)
    halo = glow(ring, 9)
    img = Image.alpha_composite(img, halo)
    img = Image.alpha_composite(img, halo)
    body = new()
    d = ImageDraw.Draw(body)
    d.ellipse(P(53, 33, 267, 247), fill=(14, 16, 20, 235))
    inner = new()
    ImageDraw.Draw(inner).ellipse(P(70, 50, 250, 230), fill=color + (60,))
    body = Image.alpha_composite(body, glow(inner, 18))
    img = Image.alpha_composite(img, body)
    img = Image.alpha_composite(img, ring)
    return img


def badge(img, text, color):
    d = ImageDraw.Draw(img)
    cx, cy, r = 244, 52, 30
    d.ellipse(P(cx - r - 3, cy - r - 3, cx + r + 3, cy + r + 3), fill=(10, 10, 12, 255))
    d.ellipse(P(cx - r, cy - r, cx + r, cy + r), fill=color + (255,))
    f = font('arialbd.ttf', 30 if len(text) == 1 else 22 if len(text) == 2 else 17)
    d.text((cx * S, cy * S + 1), text, font=f, fill=WHITE, anchor='mm')


def caption(img, word, color, sub=None):
    # slanted black ribbon with an italic word, as the 2K15 skin
    rib = new()
    d = ImageDraw.Draw(rib)
    y0, y1 = 186, 236
    d.polygon(P(36, y0 + 10, 296, y0, 286, y1 - 8, 26, y1), fill=(8, 8, 10, 235))
    for i in range(5):  # speed lines
        yy = y0 + 8 + i * 8
        d.line(P(14 + i * 3, yy, 40 + i * 3, yy), fill=(40, 40, 44, 255), width=2 * S)
        d.line(P(290 - i * 2, yy - 4, 312 - i * 2, yy - 4), fill=(40, 40, 44, 255), width=2 * S)
    img = Image.alpha_composite(img, rib)
    size = 46
    while size > 22:
        f = font('impact.ttf', size)
        w = f.getlength(word) / S
        if w <= 232: break
        size -= 2
    t = Image.new('RGBA', (C * 2, C), (0, 0, 0, 0))
    td = ImageDraw.Draw(t)
    cx, cy = C, (y0 + y1) // 2 * S
    td.text((cx, cy), word, font=f, fill=color + (255,), anchor='mm', stroke_width=5 * S, stroke_fill=color + (255,))
    t = glow(t, 3)
    td = ImageDraw.Draw(t)
    td.text((cx, cy), word, font=f, fill=(20, 20, 24, 255), anchor='mm', stroke_width=3 * S, stroke_fill=(20, 20, 24, 255))
    td.text((cx, cy), word, font=f, fill=WHITE, anchor='mm')
    t = t.transform(t.size, Image.AFFINE, (1, 0.22, -0.22 * cy, 0, 1, 0), resample=Image.BICUBIC)  # italic
    t = t.crop((C - C // 2, 0, C + C // 2, C))
    img = Image.alpha_composite(img, t)
    if sub:
        d = ImageDraw.Draw(img)
        f = font('bahnschrift.ttf', 20)
        w = f.getlength(sub) / S + 22
        x0, x1 = 160 - w / 2, 160 + w / 2
        d.rounded_rectangle(P(x0, 244, x1, 276), radius=6 * S, fill=(14, 18, 14, 240), outline=color + (255,), width=2 * S)
        d.text((160 * S, 260 * S), sub, font=f, fill=color + (255,), anchor='mm')
    return img


# ---------------------------------------------------------------- icons (white, centred on the disc, roughly 120 px)
W = (255, 255, 255, 255)


def lw(n):
    return n * S


def icon_glove(d, mirror=False):
    # boxing glove punching right (mirror = left): padded fist, thumb along its underside, laced cuff, speed lines
    def X(x):
        return 320 - x if mirror else x
    def box(x0, y0, x1, y1):
        return P(min(X(x0), X(x1)), y0, max(X(x0), X(x1)), y1)
    dark = (14, 16, 20, 255)
    d.rounded_rectangle(box(84, 104, 132, 172), radius=8 * S, fill=W)          # cuff
    d.line(P(X(100), 110, X(100), 166), fill=dark, width=lw(4))
    d.line(P(X(116), 110, X(116), 166), fill=dark, width=lw(4))
    d.rounded_rectangle(box(122, 76, 214, 170), radius=40 * S, fill=W)          # padded fist
    d.ellipse(box(132, 136, 196, 184), fill=W)                                  # thumb
    d.arc(box(132, 136, 196, 184), 180 if not mirror else 270, 270 if not mirror else 360, fill=dark, width=lw(4))
    d.line(P(X(128), 104, X(128), 168), fill=dark, width=lw(5))                 # cuff seam
    for yy, ln in ((92, 26), (124, 34), (156, 26)):                            # speed lines behind
        d.line(P(X(222), yy, X(222 + ln), yy), fill=W, width=lw(7))


def stick(d, pts, width=12):
    d.line([v * S for p in pts for v in p], fill=W, width=lw(width), joint='curve')
    for p in pts[:1] + pts[-1:]:
        d.ellipse(P(p[0] - width / 2, p[1] - width / 2, p[0] + width / 2, p[1] + width / 2), fill=W)


def icon_kick(d, mirror=False):
    def X(x):
        return 320 - x if mirror else x
    d.ellipse(P(min(X(96), X(126)), 58, max(X(96), X(126)), 88), fill=W)               # head
    stick(d, [(X(114), 94), (X(122), 150)])                                              # body
    stick(d, [(X(122), 150), (X(108), 200)])                                             # standing leg
    stick(d, [(X(122), 150), (X(170), 134), (X(218), 116)])                              # kicking leg
    stick(d, [(X(116), 108), (X(90), 132)])                                              # arm
    stick(d, [(X(116), 108), (X(148), 100)])
    for i, yy in enumerate((96, 116, 136)):
        d.line(P(X(232), yy, X(250), yy - 6), fill=W, width=lw(6))


def chevron(d, cx, cy, up, s=1.0, w=12):
    dy = -1 if up else 1
    d.line(P(cx - 34 * s, cy - dy * 16 * s, cx, cy + dy * 18 * s, cx + 34 * s, cy - dy * 16 * s), fill=W, width=lw(w), joint='curve')


def icon_shield(d, up):
    pts = [(160, 62), (214, 82), (208, 160), (160, 206), (112, 160), (106, 82)]
    d.polygon([v * S for p in pts for v in p], outline=W, width=lw(11))
    chevron(d, 160, 128 if up else 136, up, 0.85, 11)


def icon_guard_both(d):  # DEFESA: the shield with a chevron up (hold) and one down (drag down)
    pts = [(160, 58), (216, 78), (210, 158), (160, 206), (110, 158), (104, 78)]
    d.polygon([v * S for p in pts for v in p], outline=W, width=lw(11))
    chevron(d, 160, 112, True, 0.62, 10)
    chevron(d, 160, 156, False, 0.62, 10)


def icon_takedown(d):  # DERRUBADA: a fighter shooting low at the legs, an arrow down
    d.ellipse(P(84, 92, 116, 124), fill=W)                       # head, low
    stick(d, [(112, 122), (176, 140)], 13)                       # the body level
    stick(d, [(176, 140), (200, 192)], 12)                       # the back leg
    stick(d, [(150, 134), (140, 186)], 12)                       # the lead knee
    stick(d, [(112, 124), (84, 160)], 10)                        # the arms reaching
    stick(d, [(118, 128), (98, 168)], 10)
    d.line(P(232, 70, 232, 176), fill=W, width=lw(11))
    d.polygon(P(232, 198, 256, 166, 208, 166), fill=W)


def icon_height(d):
    # double vertical arrow beside a small stick figure
    d.line(P(196, 70, 196, 200), fill=W, width=lw(11))
    d.polygon(P(196, 54, 220, 88, 172, 88), fill=W)
    d.polygon(P(196, 216, 220, 182, 172, 182), fill=W)
    d.ellipse(P(104, 66, 136, 98), fill=W)
    stick(d, [(120, 104), (120, 156)])
    stick(d, [(120, 156), (104, 204)])
    stick(d, [(120, 156), (138, 204)])
    stick(d, [(120, 116), (98, 146)])
    stick(d, [(120, 116), (146, 140)])


def star(d, cx, cy, r0, r1, n=5, fill=W):
    pts = []
    for i in range(2 * n):
        a = math.pi * i / n - math.pi / 2
        r = r1 if i % 2 == 0 else r0
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    d.polygon([v * S for p in pts for v in p], fill=fill)


def icon_technical(d):
    star(d, 160, 136, 30, 72)
    d.ellipse(P(148, 124, 172, 148), fill=(14, 16, 20, 255))


def icon_getup(d):
    d.line(P(92, 204, 228, 204), fill=W, width=lw(10))
    d.line(P(160, 186, 160, 92), fill=W, width=lw(14))
    d.polygon(P(160, 56, 200, 106, 120, 106), fill=W)


def icon_lock(d):
    d.arc(P(120, 56, 200, 136), 180, 360, fill=W, width=lw(14))
    d.line(P(127, 96, 127, 120), fill=W, width=lw(14))
    d.line(P(193, 96, 193, 120), fill=W, width=lw(14))
    d.rounded_rectangle(P(104, 112, 216, 200), radius=14 * S, fill=W)
    d.ellipse(P(148, 138, 172, 162), fill=(14, 16, 20, 255))
    d.line(P(160, 156, 160, 180), fill=(14, 16, 20, 255), width=lw(8))


def icon_check(d):
    d.line(P(104, 138, 144, 178, 220, 92), fill=W, width=lw(22), joint='curve')
    for p in ((104, 138), (220, 92)):
        d.ellipse(P(p[0] - 11, p[1] - 11, p[0] + 11, p[1] + 11), fill=W)


def icon_back(d):
    d.arc(P(98, 70, 222, 194), 200, 520 - 360 + 360 + 130, fill=W, width=lw(20))
    d.polygon(P(84, 104, 136, 78, 132, 138), fill=W)


def icon_close(d):
    for a, b in (((108, 82), (212, 186)), ((212, 82), (108, 186))):
        d.line(P(*a, *b), fill=W, width=lw(22))
        for p in (a, b):
            d.ellipse(P(p[0] - 11, p[1] - 11, p[0] + 11, p[1] + 11), fill=W)


def icon_stats(d):
    for i, h in enumerate((54, 92, 70, 122)):
        x = 100 + i * 32
        d.rounded_rectangle(P(x, 196 - h, x + 22, 196), radius=4 * S, fill=W)
    d.line(P(90, 204, 230, 204), fill=W, width=lw(6))


def icon_skip(d):
    for x in (100, 150):
        d.polygon(P(x, 78, x + 52, 132, x, 186), fill=W)
    d.rounded_rectangle(P(206, 78, 224, 186), radius=4 * S, fill=W)


def icon_help(d):
    f = font('arialbd.ttf', 150)
    d.text((160 * S, 140 * S), '?', font=f, fill=W, anchor='mm')


def icon_camera(d):
    d.rounded_rectangle(P(90, 92, 230, 190), radius=16 * S, fill=W)
    d.rounded_rectangle(P(130, 74, 186, 100), radius=6 * S, fill=W)
    d.ellipse(P(126, 106, 194, 174), fill=(14, 16, 20, 255))
    d.ellipse(P(140, 120, 180, 160), fill=W)


def side_chev(d, cx, cy, left, s=1.0, w=18):
    dx = -1 if left else 1
    d.line(P(cx - dx * 20 * s, cy - 40 * s, cx + dx * 22 * s, cy, cx - dx * 20 * s, cy + 40 * s), fill=W, width=lw(w), joint='curve')


def icon_tab(left):  # LB / RB: previous / next tab (one chevron beside a tab bar)
    def f(d):
        d.rounded_rectangle(P(96, 82, 224, 102), radius=6 * S, fill=W)
        side_chev(d, 160, 150, left)
    return f


def icon_page(left):  # LT / RT: previous / next page (two chevrons)
    def f(d):
        side_chev(d, 138 if left else 182, 140, left, w=16)
        side_chev(d, 182 if left else 138, 140, left, w=16)
    return f


def icon_options(d):  # X: options (three dots)
    for x in (112, 160, 208):
        d.ellipse(P(x - 17, 123, x + 17, 157), fill=W)


def icon_info(d):  # L3: details
    d.ellipse(P(146, 72, 174, 100), fill=W)
    d.rounded_rectangle(P(146, 112, 174, 196), radius=6 * S, fill=W)


def icon_rotate(d):  # R3: rotate / view
    d.arc(P(98, 78, 222, 202), 30, 330, fill=W, width=lw(18))
    d.polygon(P(210, 82, 232, 132, 180, 124), fill=W)


def button(color, letter, word, draw_icon, sub=None):
    img = disc(color)
    ic = new()
    draw_icon(ImageDraw.Draw(ic))
    shadow = new()
    shadow.paste((0, 0, 0, 180), (0, 0), ic)
    img = Image.alpha_composite(img, glow(shadow, 3))
    img = Image.alpha_composite(img, ic)
    img = caption(img, word, color, sub)
    badge(img, letter, color)
    return img


def hexagon(draw_icon, color=GREY):
    img = new()
    pts = [(160 + 108 * math.cos(math.radians(a)), 140 + 108 * math.sin(math.radians(a))) for a in range(0, 360, 60)]
    lay = new()
    d = ImageDraw.Draw(lay)
    d.polygon([v * S for p in pts for v in p], fill=(14, 16, 20, 235), outline=color + (255,), width=lw(8))
    img = Image.alpha_composite(img, glow(lay, 6))
    img = Image.alpha_composite(img, lay)
    draw_icon(ImageDraw.Draw(img))
    return img


def ic_pause(d):
    d.rounded_rectangle(P(122, 92, 150, 188), radius=6 * S, fill=W)
    d.rounded_rectangle(P(170, 92, 198, 188), radius=6 * S, fill=W)


def ic_menu(d):
    for y in (102, 140, 178):
        d.rounded_rectangle(P(108, y - 11, 212, y + 11), radius=11 * S, fill=W)


def ic_play(d):
    d.polygon(P(132, 88, 210, 140, 132, 192), fill=W)


def stick_base():
    img = new()
    ring = new()
    d = ImageDraw.Draw(ring)
    d.ellipse(P(50, 30, 270, 250), outline=(225, 40, 40, 255), width=lw(7))
    img = Image.alpha_composite(img, glow(ring, 8))
    body = new()
    ImageDraw.Draw(body).ellipse(P(53, 33, 267, 247), fill=(16, 16, 20, 200))
    img = Image.alpha_composite(img, body)
    img = Image.alpha_composite(img, ring)
    d = ImageDraw.Draw(img)
    for a in (0, 90, 180, 270):
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        cx, cy = 160 + 92 * ca, 140 + 92 * sa
        tip = (cx + 10 * ca, cy + 10 * sa)
        l = (cx - 8 * ca - 10 * sa, cy - 8 * sa + 10 * ca)
        r = (cx - 8 * ca + 10 * sa, cy - 8 * sa - 10 * ca)
        d.polygon([v * S for p in (tip, l, r) for v in p], fill=(240, 90, 80, 255))
    return img


def stick_knob():
    img = new()
    for i in range(30):
        r = 60 - i * 1.2
        g = int(120 + i * 3.5)
        ImageDraw.Draw(img).ellipse(P(160 - r - i * 0.4, 140 - r - i * 0.6, 160 + r - i * 0.4, 140 + r - i * 0.6), fill=(g, g, g + 6, 255))
    ImageDraw.Draw(img).ellipse(P(100, 80, 220, 200), outline=(235, 235, 240, 255), width=lw(4))
    return img


def dpad():
    img = new()
    lay = new()
    d = ImageDraw.Draw(lay)
    a, h = 148, 48
    for box in ((160 - h, 160 - a, 160 + h, 160 + a), (160 - a, 160 - h, 160 + a, 160 + h)):
        d.rounded_rectangle(P(*box), radius=18 * S, fill=(18, 18, 22, 235), outline=(214, 214, 224, 255), width=lw(6))
    d.rounded_rectangle(P(160 - h + 3, 160 - h + 3, 160 + h - 3, 160 + h - 3), radius=4 * S, fill=(18, 18, 22, 255))
    img = Image.alpha_composite(img, glow(lay, 6))
    img = Image.alpha_composite(img, lay)
    d = ImageDraw.Draw(img)
    for a_ in (0, 90, 180, 270):
        ca, sa = math.cos(math.radians(a_)), math.sin(math.radians(a_))
        cx, cy = 160 + 100 * ca, 160 + 100 * sa
        tip = (cx + 22 * ca, cy + 22 * sa)
        l = (cx - 16 * ca - 22 * sa, cy - 16 * sa + 22 * ca)
        r = (cx - 16 * ca + 22 * sa, cy - 16 * sa - 22 * ca)
        d.polygon([v * S for p in (tip, l, r) for v in p], fill=W)
    d.ellipse(P(138, 138, 182, 182), outline=(140, 140, 150, 255), width=lw(3))
    return img


CELLS = [
    button(BLUE, 'X', 'SOCO ESQ.', lambda d: icon_glove(d, True)),                 # 0
    button(YELLOW, 'Y', 'SOCO DIR.', lambda d: icon_glove(d, False)),              # 1
    button(GREEN, 'A', 'CHUTE ESQ.', lambda d: icon_kick(d, True)),                # 2
    button(RED, 'B', 'CHUTE DIR.', lambda d: icon_kick(d, False)),                 # 3
    button(ORANGE, 'LT', 'ALTURA', icon_height, 'DERRUBADA'),                      # 4
    button(PURPLE, 'LB', 'TÉCNICO', icon_technical),                               # 5
    button(GREY, 'RT', 'DEF. BAIXA', lambda d: icon_shield(d, False)),             # 6
    button(GREY, 'RB', 'DEF. ALTA', lambda d: icon_shield(d, True), 'ESQUIVA'),    # 7
    button(GREY, 'L3', 'LEVANTAR', icon_getup),                                    # 8
    button(RED, 'R3', 'SUBMISSÃO', icon_lock),                                     # 9
    button(GREEN, 'A', 'ACEITAR', icon_check),                                     # 10
    button(RED, 'B', 'VOLTAR', icon_back),                                         # 11
    button(YELLOW, 'Y', 'ESTATÍSTICAS', icon_stats),                               # 12
    button(RED, 'B', 'FECHAR', icon_close),                                        # 13
    button(GREEN, 'A', 'PULAR', icon_skip),                                        # 14
    button(GREY, 'BACK', 'AJUDA', icon_help),                                      # 15
    button(GREY, 'RB', 'CÂMERA', icon_camera),                                     # 16
    hexagon(ic_pause),                                                             # 17
    hexagon(ic_menu),                                                              # 18
    hexagon(ic_play, GREEN),                                                       # 19
    stick_base(),                                                                  # 20
    stick_knob(),                                                                  # 21
    dpad(),                                                                        # 22
    button(BLUE, 'X', 'OPÇÕES', icon_options),                                     # 23 (menus)
    button(PURPLE, 'LB', 'ABA ANT.', icon_tab(True)),                              # 24
    button(PURPLE, 'RB', 'PRÓX. ABA', icon_tab(False)),                            # 25
    button(ORANGE, 'LT', 'PÁG. ANT.', icon_page(True)),                            # 26
    button(ORANGE, 'RT', 'PRÓX. PÁG.', icon_page(False)),                          # 27
    button(GREY, 'L3', 'DETALHES', icon_info),                                     # 28
    button(GREY, 'R3', 'VISTA', icon_rotate),                                      # 29
    button(GREY, 'RB', 'DEFESA', icon_guard_both, 'ARRASTE: BAIXA'),                      # 30 (fight gestures: hold = high, drag down = low)
    button(ORANGE, 'LT', 'DERRUBADA', icon_takedown),                              # 31 (LT + the grapple stick)
]

atlas = Image.new('RGBA', (1280, 320 * ((len(CELLS) + 3) // 4)), (0, 0, 0, 0))
for i, c in enumerate(CELLS):
    atlas.paste(c.resize((320, 320), Image.LANCZOS), ((i % 4) * 320, (i // 4) * 320))
atlas.save(sys.argv[1], optimize=True)
prev = Image.new('RGBA', atlas.size, (40, 40, 44, 255))
prev.alpha_composite(atlas)
prev.convert('RGB').resize((atlas.width // 2, atlas.height // 2)).save(sys.argv[2], quality=88)
print('cells', len(CELLS), atlas.size)
