# UFC touch skin: octagon buttons with one MMA icon per action. Same cells as make_skin.py (4 columns of 320x320, centre
# (160,140), r 110; stick knob r 60; d-pad centre (160,160) r 148), so TouchPad draws either atlas the same way.
#   python tools/android/make_skin_ufc.py android/assets/ufc_skin_octogono.png preview.jpg
#   python tools/android/make_skin_ufc.py android/assets/ufc_skin_reborn.png preview.jpg --gold   (Undisputed Reborn)
import math, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops

S = 3
C = 320 * S
F = 'C:/Windows/Fonts/'
W, INK, RED, DRED = (255, 255, 255, 255), (12, 12, 15, 255), (226, 24, 32, 255), (140, 10, 16, 255)
STEEL = (178, 184, 194, 255)
BEVEL, BEVEL2 = (236, 239, 244, 255), (92, 97, 108, 255)
STICK = (((240, 243, 247, 255), (84, 88, 98, 255)), ((236, 40, 46, 255), (120, 8, 14, 255)), ((150, 12, 18, 255), (214, 28, 34, 255)))
if '--gold' in sys.argv:
    RED, DRED = (226, 172, 44, 255), (138, 96, 18, 255)
    BEVEL, BEVEL2 = (255, 236, 176, 255), (122, 86, 26, 255)
    STICK = ((BEVEL, BEVEL2), ((240, 190, 66, 255), (134, 92, 14, 255)), ((150, 104, 20, 255), (232, 178, 50, 255)))
XA, XB, XX, XY, XG = (84, 178, 62), (220, 60, 46), (46, 124, 214), (232, 180, 36), (96, 101, 112)


def new(): return Image.new('RGBA', (C, C), (0, 0, 0, 0))
def P(*v): return [x * S for x in v]
def over(a, b): return Image.alpha_composite(a, b)
def blur(i, r): return i.filter(ImageFilter.GaussianBlur(r * S))
def font(n, s): return ImageFont.truetype(F + n, int(s * S))


def octo(r, cx=160, cy=140):
    return [v * S for k in range(8) for v in (cx + r * math.cos(math.radians(22.5 + 45 * k)), cy + r * math.sin(math.radians(22.5 + 45 * k)))]


def poly_mask(pts):
    m = Image.new('L', (C, C), 0)
    ImageDraw.Draw(m).polygon(pts, fill=255)
    return m


def vgrad(top, bottom, y0, y1):
    g = Image.new('RGBA', (1, C))
    for y in range(C):
        t = min(1, max(0, (y / S - y0) / (y1 - y0)))
        g.putpixel((0, y), tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)))
    return g.resize((C, C))


def fence(r, alpha, cx=160, cy=140, step=17):
    lay = new()
    d = ImageDraw.Draw(lay)
    for k in range(-24, 25):
        x = k * step
        d.line(P(cx + x - 160, cy - 160, cx + x + 160, cy + 160), fill=(255, 255, 255, alpha), width=S + 1)
        d.line(P(cx + x + 160, cy - 160, cx + x - 160, cy + 160), fill=(255, 255, 255, alpha), width=S + 1)
    out = new()
    out.paste(lay, (0, 0), poly_mask(octo(r, cx, cy)))
    return out


def plate(accent=RED, r=118):
    """The octagon: drop shadow, steel bevel, coloured band, black mat with the cage's mesh."""
    img = new()
    sh = new()
    ImageDraw.Draw(sh).polygon(octo(r + 2, 160, 144), fill=(0, 0, 0, 210))
    img = over(img, blur(sh, 5))
    for rad, fill in ((r, vgrad(BEVEL, BEVEL2, 30, 250)), (r - 5, vgrad((40, 42, 48, 255), (14, 14, 17, 255), 30, 250)),
                      (r - 8, vgrad(accent, tuple(int(c * .55) for c in accent[:3]) + (255,), 30, 250)),
                      (r - 16, vgrad((38, 39, 45, 240), (10, 10, 12, 240), 40, 240))):
        lay = new()
        lay.paste(fill, (0, 0), poly_mask(octo(rad)))
        img = over(img, lay)
    return over(img, fence(r - 16, 15))


def limb(d, pts, w0, w1, fill):
    """A tapered polyline with round joints."""
    seg = [math.dist(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]
    total, run = sum(seg), 0
    for (a, b), n in zip(zip(pts, pts[1:]), seg):
        steps = max(2, int(n * 2))
        for i in range(steps + 1):
            t = i / steps
            r = (w0 + (w1 - w0) * (run + n * t) / total) / 2
            x, y = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
            d.ellipse(P(x - r, y - r, x + r, y + r), fill=fill)
        run += n


def dot(d, x, y, r, fill): d.ellipse(P(x - r, y - r, x + r, y + r), fill=fill)


class Icon:
    """Parts added back to front; every part gets a dark outline, so overlapping limbs stay readable when small."""
    def __init__(self): self.img = new()
    def add(self, fn, gap=3.2):
        lay = new()
        fn(ImageDraw.Draw(lay))
        if gap:
            a = lay.getchannel('A')
            k = int(gap * S) * 2 + 1
            small = a.resize((C // 3, C // 3)).filter(ImageFilter.MaxFilter(max(3, (k // 3) | 1))).resize((C, C))
            out = new()
            out.paste(INK, (0, 0), small)
            self.img = over(self.img, out)
        self.img = over(self.img, lay)
        return self
    def limb(self, pts, w0, w1=None, fill=W, gap=3.2): return self.add(lambda d: limb(d, pts, w0, w1 or w0, fill), gap)
    def dot(self, x, y, r, fill=W, gap=3.2): return self.add(lambda d: dot(d, x, y, r, fill), gap)
    def poly(self, *pts, fill=W, gap=3.2): return self.add(lambda d: d.polygon(P(*pts), fill=fill), gap)
    def box(self, x0, y0, x1, y1, r, fill=W, gap=3.2): return self.add(lambda d: d.rounded_rectangle(P(x0, y0, x1, y1), radius=r * S, fill=fill), gap)
    def flip(self):
        self.img = self.img.transpose(Image.FLIP_LEFT_RIGHT)
        return self
    def place(self, k, dx, dy):  # scaled about the centre, then moved (clear of the letter's badge)
        self.img = self.img.transform((C, C), Image.AFFINE, (1 / k, 0, (160 - (160 + dx) / k) * S, 0, 1 / k, (140 - (140 + dy) / k) * S), resample=Image.BICUBIC)
        return self
    def arrow(self, x, y0, y1, w=11, head=19, fill=RED, both=False):
        s = 1 if y1 > y0 else -1
        h = head * 1.15
        def f(d):
            d.rectangle(P(x - w / 2, min(y0 + (s * h if both else 0), y1 - s * h), x + w / 2, max(y0 + (s * h if both else 0), y1 - s * h)), fill=fill)
            d.polygon(P(x - head, y1 - s * h, x + head, y1 - s * h, x, y1), fill=fill)
            if both: d.polygon(P(x - head, y0 + s * h, x + head, y0 + s * h, x, y0), fill=fill)
        return self.add(f)


# ------------------------------------------------------------------ the fight (drawn facing right; .flip() for the left)
def punch():
    i = Icon()
    for y, x in ((108, 66), (140, 56), (172, 66)): i.box(x, y - 4, x + 26, y + 4, 4, W, 0)  # speed lines
    i.box(88, 112, 132, 170, 8)                                    # wrist
    i.add(lambda d: d.rounded_rectangle(P(112, 92, 190, 186), radius=24 * S, fill=RED))  # padded back of the hand
    for k in range(4): i.box(170, 90 + k * 23.5, 226, 111 + k * 23.5, 10, W, 2.4)        # the open fingers
    i.add(lambda d: d.rounded_rectangle(P(150, 86, 196, 190), radius=15 * S, fill=RED), 2.4)     # knuckle pad
    i.limb([(130, 168), (160, 170), (190, 160)], 25, 20, W, 2.6)   # thumb
    i.box(98, 104, 120, 178, 6, DRED, 2.4)                          # strap
    i.box(103, 130, 115, 152, 3, W, 0)
    return i


def kick():
    i = Icon()
    i.limb([(112, 106), (86, 122), (72, 100)], 15, 12).dot(71, 97, 11, RED)
    i.limb([(142, 158), (136, 192), (126, 226)], 27, 14).limb([(124, 228), (142, 230)], 12, 9)   # standing leg
    i.limb([(146, 152), (188, 118), (226, 74)], 30, 14).limb([(228, 72), (240, 84)], 13, 9)      # the kick
    i.limb([(116, 108), (142, 150)], 34, 28)
    i.add(lambda d: (limb(d, [(138, 146), (168, 134)], 31, 27, RED), limb(d, [(140, 146), (139, 178)], 31, 27, RED)), 0)
    i.limb([(122, 110), (146, 122), (158, 98)], 15, 12).dot(159, 94, 11, RED)
    i.dot(104, 76, 17)
    return i


def height():
    i = Icon()
    i.limb([(112, 160), (100, 194), (98, 226)], 25, 15).limb([(132, 160), (146, 194), (148, 226)], 25, 15)
    i.limb([(122, 106), (122, 156)], 46, 34)
    i.add(lambda d: (limb(d, [(116, 158), (108, 182)], 28, 26, RED), limb(d, [(128, 158), (138, 182)], 28, 26, RED)), 0)
    i.limb([(142, 104), (156, 126), (142, 98)], 14, 12).dot(140, 94, 12, RED)
    i.limb([(102, 104), (90, 126), (106, 100)], 14, 12).dot(106, 96, 12, RED)
    i.dot(122, 70, 17)
    i.arrow(206, 64, 218, both=True)
    return i


def technical():  # the black belt's knot: technique
    i = Icon()
    i.poly(150, 134, 112, 222, 142, 232, 172, 146).poly(170, 134, 208, 222, 178, 232, 148, 146)
    i.poly(119, 205, 112, 222, 142, 232, 149, 214, fill=RED, gap=0).poly(201, 205, 208, 222, 178, 232, 171, 214, fill=RED, gap=0)
    i.poly(62, 98, 150, 112, 150, 146, 62, 132).poly(258, 98, 170, 112, 170, 146, 258, 132)
    i.add(lambda d: d.rounded_rectangle(P(134, 98, 186, 158), radius=12 * S, fill=W))
    i.add(lambda d: d.line(P(142, 146, 178, 110), fill=INK, width=5 * S), 0)
    i.add(lambda d: star(d, 160, 66, 24, 10, RED), 2)
    return i


def star(d, cx, cy, a, b, fill):
    d.polygon([v * S for k in range(10) for v in (cx + (a if k % 2 == 0 else b) * math.sin(math.pi * k / 5), cy - (a if k % 2 == 0 else b) * math.cos(math.pi * k / 5))], fill=fill)


def glove(i, x, y, a=0, s=1.0):
    g = Image.new('RGBA', (C, C), (0, 0, 0, 0))
    d = ImageDraw.Draw(g)
    d.rounded_rectangle(P(160 - 20 * s, 160 - 24 * s, 160 + 20 * s, 160 + 20 * s), radius=int(13 * s * S), fill=RED)
    d.rounded_rectangle(P(160 - 15 * s, 160 + 14 * s, 160 + 15 * s, 160 + 27 * s), radius=int(4 * s * S), fill=W)
    for k in range(4):  # the open fingers
        x0 = 160 + (k * 10 - 20) * s
        d.rounded_rectangle(P(x0, 160 - 27 * s, x0 + 10 * s, 160 - 5 * s), radius=int(4.5 * s * S), fill=W, outline=INK, width=int(1.6 * S))
    g = g.rotate(a, center=(160 * S, 160 * S), resample=Image.BICUBIC)
    g = ImageChops.offset(g, int((x - 160) * S), int((y - 160) * S))
    i.add(lambda d_: d_._image.paste(g, (0, 0), g))


def bust(i):
    i.poly(98, 232, 88, 176, 104, 150, 140, 138, 180, 138, 216, 150, 232, 176, 222, 232)
    i.box(144, 112, 176, 150, 8)


def guard_high():
    i = Icon()
    bust(i)
    i.add(lambda d: d.ellipse(P(128, 54, 192, 134), fill=W))
    i.add(lambda d: (dot(d, 148, 92, 4.5, INK), dot(d, 172, 92, 4.5, INK)), 0)
    i.limb([(86, 200), (112, 128)], 30, 24).limb([(234, 200), (208, 128)], 30, 24)
    glove(i, 120, 98, -10, 1.15)
    glove(i, 200, 98, 10, 1.15)
    return i


def guard_low():
    i = Icon()
    i.poly(112, 234, 98, 130, 112, 106, 142, 96, 178, 96, 208, 106, 222, 130, 208, 234)
    i.box(146, 78, 174, 106, 7)
    i.add(lambda d: d.ellipse(P(134, 38, 186, 98), fill=W))
    i.limb([(98, 122), (84, 168), (128, 184)], 27, 22).limb([(222, 122), (236, 168), (192, 184)], 27, 22)
    glove(i, 136, 186, -62, 1.1)
    glove(i, 184, 186, 62, 1.1)
    return i


def guard_both():  # DEFESA: the high guard, with the drag-down arrow for the low one
    i = guard_high().place(.86, -18, 0)
    return i.arrow(232, 120, 214, 12, 20)
def takedown():  # DERRUBADA: the double-leg shot (a fighter driving in low), an arrow down
    i = Icon()
    i.limb([(176, 150), (206, 186), (226, 222)], 27, 14)                 # the back leg driving
    i.limb([(150, 150), (128, 190), (150, 224)], 27, 14)                 # the lead knee
    i.limb([(96, 120), (176, 150)], 40, 30)                               # the body, level
    i.add(lambda d: limb(d, [(150, 140), (178, 152)], 32, 28, RED), 0)    # the shorts
    i.limb([(102, 122), (72, 168)], 15, 12).dot(70, 172, 11, RED)
    i.limb([(110, 128), (92, 176)], 15, 12).dot(91, 180, 11, RED)
    i.dot(84, 100, 17)
    i.arrow(236, 70, 200, 12, 20)
    return i
def get_up():
    i = Icon()
    i.limb([(108, 160), (116, 208), (70, 222)], 27, 14)                 # the knee on the mat
    i.limb([(134, 106), (174, 136), (178, 166)], 15, 12).dot(178, 168, 11, RED)
    i.limb([(114, 156), (160, 168), (156, 220)], 29, 15).limb([(156, 224), (176, 225)], 13, 10)
    i.limb([(134, 108), (110, 154)], 34, 29)
    i.add(lambda d: (limb(d, [(110, 154), (140, 163)], 30, 28, RED), limb(d, [(109, 154), (112, 182)], 30, 26, RED)), 0)
    i.limb([(126, 108), (100, 132), (84, 112)], 15, 12).dot(83, 109, 11, RED)
    i.dot(146, 78, 17)
    i.arrow(220, 190, 70, 13, 22)
    return i


def choke():  # the rear naked choke
    i = Icon()
    i.add(lambda d: d.ellipse(P(172, 46, 226, 110), fill=STEEL))         # the one behind
    i.poly(176, 236, 196, 124, 226, 122, 248, 150, 244, 190, 218, 236, fill=STEEL)
    i.poly(84, 236, 76, 186, 94, 164, 128, 152, 168, 152, 202, 164, 218, 186, 210, 236)
    i.add(lambda d: d.ellipse(P(112, 62, 178, 144), fill=W))
    i.add(lambda d: (d.line(P(124, 94, 138, 100), fill=INK, width=5 * S), d.line(P(152, 100, 166, 94), fill=INK, width=5 * S),
                     d.ellipse(P(138, 116, 152, 130), fill=INK)), 0)
    i.limb([(236, 150), (206, 186), (150, 168), (102, 148)], 34, 25, STEEL)  # the arm round the neck
    glove(i, 92, 140, 66, 1.0)
    return i


# ------------------------------------------------------------------ the menus
def accept():
    i = Icon()
    return i.add(lambda d: (d.line(P(98, 146, 142, 190, 226, 92), fill=W, width=27 * S, joint='curve'), [dot(d, x, y, 13.5, W) for x, y in ((98, 146), (226, 92))]))


def back(): return Icon().add(lambda d: (d.arc(P(98, 92, 222, 202), 270, 90, fill=W, width=22 * S), d.rectangle(P(118, 92, 161, 114), fill=W),
                                        d.rectangle(P(96, 180, 161, 202), fill=W), d.polygon(P(76, 103, 124, 66, 124, 140), fill=W)))


def stats():
    i = Icon()
    for k, h in enumerate((46, 78, 60, 112)): i.box(84 + k * 40, 202 - h, 114 + k * 40, 202, 5, RED if k == 3 else W)
    return i


def close(): return Icon().add(lambda d: (limb(d, [(112, 92), (208, 188)], 27, 27, W), limb(d, [(208, 92), (112, 188)], 27, 27, W)))
def skip(): return Icon().poly(86, 86, 142, 140, 86, 194).poly(140, 86, 196, 140, 140, 194).box(204, 86, 224, 194, 5, RED)


def mark(t, f='impact.ttf', size=150):
    return Icon().add(lambda d: d.text(P(160, 140), t, font=font(f, size), fill=W, anchor='mm'))


def camera():
    i = Icon().box(132, 82, 188, 120, 8).box(82, 100, 238, 198, 16)
    return i.add(lambda d: (dot(d, 160, 148, 35, INK), dot(d, 160, 148, 25, RED), dot(d, 160, 148, 11, INK)), 0)


def pause(): return Icon().box(116, 88, 148, 192, 5).box(172, 88, 204, 192, 5)


def menu():
    i = Icon()
    for y in (100, 140, 180): i.box(100, y - 11, 220, y + 11, 5, RED if y == 140 else W)
    return i


def play(): return Icon().poly(122, 78, 222, 140, 122, 202)


def options():
    i = Icon()
    for k, (y, x) in enumerate(((98, 192), (140, 124), (182, 176))): i.box(90, y - 6, 230, y + 6, 6).dot(x, y, 16, RED)
    return i


def chev(i, x, fill=W): return i.add(lambda d: limb(d, [(x + 22, 92), (x - 22, 140), (x + 22, 188)], 22, 22, fill))
def tab():
    i = chev(Icon(), 136)
    return i.box(188, 82, 206, 198, 5, RED)
def page(): return chev(chev(Icon(), 188, RED), 132)


def rotate():
    return Icon().add(lambda d: (d.arc(P(92, 76, 220, 204), 60, 345, fill=W, width=21 * S), d.polygon(P(176, 126, 242, 126, 209, 168), fill=W)))


# ------------------------------------------------------------------ the cells
def caption(img, word):
    size = 47
    while font('impact.ttf', size).getlength(word) / S > 262: size -= 1
    f = font('impact.ttf', size)
    lay = new()
    d = ImageDraw.Draw(lay)
    cy = 272 * S
    d.text((160 * S, cy), word, font=f, fill=INK, anchor='mm', stroke_width=6 * S, stroke_fill=INK)
    d.text((160 * S, cy), word, font=f, fill=W, anchor='mm')
    lay = lay.transform(lay.size, Image.AFFINE, (1, .16, -.16 * cy, 0, 1, 0), resample=Image.BICUBIC)
    return over(img, lay)


def badge(img, text, color):
    lay = new()
    d = ImageDraw.Draw(lay)
    d.polygon(octo(37, 246, 50), fill=INK)
    d.polygon(octo(33, 246, 50), fill=W)
    d.polygon(octo(29, 246, 50), fill=color + (255,))
    d.text((246 * S, 50 * S), text, font=font('arialbd.ttf', {1: 38, 2: 27}.get(len(text), 18)), fill=W, anchor='mm')
    return over(img, lay)


def button(letter, color, word, icon):
    return badge(caption(over(plate(), icon.img), word), letter, color)


def small(icon, accent=RED): return over(plate(accent, 112), icon.img)


def arrows(img, cx, cy, at, size, fill):
    d = ImageDraw.Draw(img)
    for a in (0, 90, 180, 270):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        x, y = cx + at * c, cy + at * s
        d.polygon([v * S for p in ((x + size * c, y + size * s), (x - size * .7 * c - size * s, y - size * .7 * s + size * c),
                                   (x - size * .7 * c + size * s, y - size * .7 * s - size * c)) for v in p], fill=fill)
    return img


def stick_base():  # the cage from above
    img = over(plate(), fence(102, 34))
    lay = new()
    ImageDraw.Draw(lay).polygon(octo(66), fill=(8, 8, 10, 190), outline=(200, 205, 214, 130), width=2 * S)
    return arrows(over(img, lay), 160, 140, 83, 11, W)


def stick_knob():
    img = new()
    sh = new()
    dot(ImageDraw.Draw(sh), 160, 145, 60, (0, 0, 0, 190))
    img = over(img, blur(sh, 4))
    for r, top, bottom in ((60, *STICK[0]), (54, *STICK[1]), (41, *STICK[2])):
        m = Image.new('L', (C, C), 0)
        dot(ImageDraw.Draw(m), 160, 140, r, 255)
        lay = new()
        lay.paste(vgrad(top, bottom, 140 - r, 140 + r), (0, 0), m)
        img = over(img, lay)
    lay = new()
    ImageDraw.Draw(lay).polygon(octo(27), outline=W, width=5 * S)
    return over(img, lay)


def dpad():
    a, h, c = 146, 49, 15
    pts = lambda g: [v for x, y in ((-h + c, -a), (h - c, -a), (h, -a + c), (h, -h), (a - c, -h), (a, -h + c), (a, h - c), (a - c, h), (h, h), (h, a - c), (h - c, a),
                                    (-h + c, a), (-h, a - c), (-h, h), (-a + c, h), (-a, h - c), (-a, -h + c), (-a + c, -h), (-h, -h), (-h, -a + c))
                     for v in ((160 + x - math.copysign(g, x)) * S, (160 + y - math.copysign(g, y)) * S)]
    img = new()
    for g, t, b in ((0, BEVEL, BEVEL2), (5, (20, 20, 24, 255), (14, 14, 17, 255)), (8, RED, DRED), (13, (38, 39, 45, 240), (10, 10, 12, 240))):
        lay = new()
        lay.paste(vgrad(t, b, 14, 306), (0, 0), poly_mask(pts(g)))
        img = over(img, lay)
    d = ImageDraw.Draw(img)
    d.polygon(octo(26, 160, 160), outline=(200, 205, 214, 190), width=3 * S)
    return arrows(img, 160, 160, 98, 23, W)


CELLS = [
    button('X', XX, 'SOCO ESQ.', punch().flip()), button('Y', XY, 'SOCO DIR.', punch()),
    button('A', XA, 'CHUTE ESQ.', kick().flip().place(.88, -10, 10)), button('B', XB, 'CHUTE DIR.', kick().place(.86, -16, 10)),
    button('LT', XG, 'ALTURA', height()), button('LB', XG, 'TÉCNICO', technical()),
    button('RT', XG, 'DEF. BAIXA', guard_low()), button('RB', XG, 'DEF. ALTA', guard_high()),
    button('L3', XG, 'LEVANTAR', get_up()), button('R3', XG, 'SUBMISSÃO', choke().place(.9, -10, 8)),
    button('A', XA, 'ACEITAR', accept()), button('B', XB, 'VOLTAR', back()),
    button('Y', XY, 'ESTATÍSTICAS', stats()), button('B', XB, 'FECHAR', close()),
    button('A', XA, 'PULAR', skip()), button('BACK', XG, 'AJUDA', mark('?')),
    button('RB', XG, 'CÂMERA', camera()), small(pause()), small(menu()), small(play(), XA + (255,)),
    stick_base(), stick_knob(), dpad(), button('X', XX, 'OPÇÕES', options()),
    button('LB', XG, 'ABA ANT.', tab()), button('RB', XG, 'PRÓX. ABA', tab().flip()),
    button('LT', XG, 'PÁG. ANT.', page()), button('RT', XG, 'PRÓX. PÁG.', page().flip()),
    button('L3', XG, 'DETALHES', mark('i')), button('R3', XG, 'VISTA', rotate()),
    button('RB', XG, 'DEFESA', guard_both()), button('LT', XG, 'DERRUBADA', takedown()),   # 30, 31: the fight gestures' set
]

if __name__ == '__main__':
    atlas = Image.new('RGBA', (1280, 320 * ((len(CELLS) + 3) // 4)), (0, 0, 0, 0))
    for n, c in enumerate(CELLS):
        atlas.paste(c.resize((320, 320), Image.LANCZOS), ((n % 4) * 320, (n // 4) * 320))
    atlas.save(sys.argv[1], optimize=True)
    prev = Image.new('RGBA', atlas.size, (62, 66, 76, 255))
    prev.alpha_composite(atlas)
    prev.convert('RGB').save(sys.argv[2], quality=90)
    print('cells', len(CELLS), atlas.size)
