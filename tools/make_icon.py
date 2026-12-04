"""Gera os ícones do Downloader a partir de um único desenho (seta dupla sobre uma barra).

- src/App/Assets/app.ico            ícone do programa (símbolo branco num quadrado azul)
- src/App/Assets/tray/<tema>-NN.ico  ícones monocromáticos da bandeja, um por quadro/estado
- src/App/TrayIcons.rc2              recursos dos ícones da bandeja (incluído pelo App.rc)

Índices dos quadros (os mesmos usados em TrayAnimator.cpp):
  0 = parado, 1..8 = baixando (animação), 9 = concluído, 10 = pausado, 11 = falhou
Ids de recurso: tema escuro = 200 + índice, tema claro = 300 + índice.

uso: python tools/make_icon.py
"""

import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
APP_DIR = os.path.join(HERE, "..", "src", "App")
ASSETS = os.path.join(APP_DIR, "Assets")
TRAY_DIR = os.path.join(ASSETS, "tray")

CANVAS = 256
APP_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
TRAY_SIZES = [16, 20, 24, 32, 40, 48, 64]
ANIMATION_FRAMES = 8
# Brilho de cada seta ao longo dos 8 quadros; a de baixo segue a de cima com atraso.
PULSE = [1.0, 0.8, 0.55, 0.35, 0.35, 0.35, 0.55, 0.8]
PULSE_DELAY = 2

# Desenho em coordenadas de uma tela de 256 px.
STROKE = 34
CHEVRON_LEFT = 50
CHEVRON_RIGHT = 206
CHEVRON_DEPTH = 62
CHEVRON_SPACING = 72
CHEVRON_TOP = 34
GLYPH_TOP = 12
GLYPH_BOTTOM = 192
BASE_BAR = (40, 208, 216, 240)

THEMES = {
    "dark": {"color": (255, 255, 255, 255), "resource_base": 200},
    "light": {"color": (24, 24, 24, 255), "resource_base": 300},
}
APP_GRADIENT_TOP = (64, 140, 255)
APP_GRADIENT_BOTTOM = (20, 78, 214)
APP_CORNER = 60
APP_MARGIN = 8
APP_GLYPH_SCALE = 0.66


def chevron(draw, top, color):
    middle = CANVAS // 2
    points = [(CHEVRON_LEFT, top), (middle, top + CHEVRON_DEPTH), (CHEVRON_RIGHT, top)]
    draw.line(points, fill=color, width=STROKE, joint="curve")
    radius = STROKE // 2
    for x, y in (points[0], points[2]):
        draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=color)


def base_bar(draw, color):
    draw.rounded_rectangle(BASE_BAR, radius=(BASE_BAR[3] - BASE_BAR[1]) // 2, fill=color)


def clipped_layer(paint):
    """Desenha numa camada e mantém só a faixa do símbolo (acima da barra), para a animação 'escorrer'."""
    layer = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    paint(ImageDraw.Draw(layer))
    mask = Image.new("L", (CANVAS, CANVAS), 0)
    ImageDraw.Draw(mask).rectangle((0, GLYPH_TOP, CANVAS, GLYPH_BOTTOM), fill=255)
    clipped = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    clipped.paste(layer, (0, 0), mask)
    return clipped


def glyph_idle(color):
    def paint(draw):
        chevron(draw, CHEVRON_TOP, color)
        chevron(draw, CHEVRON_TOP + CHEVRON_SPACING, color)
    return paint


def with_alpha(color, intensity):
    return color[:3] + (round(color[3] * intensity),)


def glyph_moving(color, frame):
    """Pulso que desce: a seta de cima acende, depois a de baixo, e o ciclo recomeça."""

    def paint(draw):
        for index in range(2):
            intensity = PULSE[(frame - index * PULSE_DELAY) % ANIMATION_FRAMES]
            chevron(draw, CHEVRON_TOP + index * CHEVRON_SPACING, with_alpha(color, intensity))
    return paint


def glyph_done(color):
    def paint(draw):
        draw.line([(58, 104), (108, 154), (198, 52)], fill=color, width=STROKE + 4, joint="curve")
    return paint


def glyph_paused(color):
    def paint(draw):
        draw.rounded_rectangle((74, 36, 112, 180), radius=12, fill=color)
        draw.rounded_rectangle((144, 36, 182, 180), radius=12, fill=color)
    return paint


def glyph_failed(color):
    def paint(draw):
        draw.line([(72, 44), (184, 168)], fill=color, width=STROKE + 4)
        draw.line([(184, 44), (72, 168)], fill=color, width=STROKE + 4)
    return paint


def render(paint, color):
    image = clipped_layer(paint)
    base_bar(ImageDraw.Draw(image), color)
    return image


def tray_frames(color):
    frames = [glyph_idle(color)]
    frames += [glyph_moving(color, frame) for frame in range(ANIMATION_FRAMES)]
    frames += [glyph_done(color), glyph_paused(color), glyph_failed(color)]
    return [render(paint, color) for paint in frames]


def app_icon():
    image = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    gradient = Image.new("RGBA", (CANVAS, CANVAS))
    pixels = gradient.load()
    for y in range(CANVAS):
        mix = y / (CANVAS - 1)
        row = tuple(round(top + (bottom - top) * mix) for top, bottom in zip(APP_GRADIENT_TOP, APP_GRADIENT_BOTTOM))
        for x in range(CANVAS):
            pixels[x, y] = row + (255,)
    mask = Image.new("L", (CANVAS, CANVAS), 0)
    ImageDraw.Draw(mask).rounded_rectangle((APP_MARGIN, APP_MARGIN, CANVAS - APP_MARGIN, CANVAS - APP_MARGIN),
                                           APP_CORNER, fill=255)
    image.paste(gradient, (0, 0), mask)
    white = (255, 255, 255, 255)
    glyph = render(glyph_idle(white), white)
    size = round(CANVAS * APP_GLYPH_SCALE)
    glyph = glyph.resize((size, size), Image.LANCZOS)
    corner = (CANVAS - size) // 2
    image.alpha_composite(glyph, (corner, corner + 4))
    return image


def save_ico(image, path, sizes):
    image.save(path, sizes=[(size, size) for size in sizes])


def main():
    os.makedirs(TRAY_DIR, exist_ok=True)
    save_ico(app_icon(), os.path.join(ASSETS, "app.ico"), APP_SIZES)
    lines = ["// Gerado por tools/make_icon.py. Não edite à mão."]
    for theme, spec in THEMES.items():
        for index, frame in enumerate(tray_frames(spec["color"])):
            name = f"{theme}-{index:02}.ico"
            save_ico(frame, os.path.join(TRAY_DIR, name), TRAY_SIZES)
            lines.append(f'{spec["resource_base"] + index} ICON "Assets\\\\tray\\\\{name}"')
    with open(os.path.join(APP_DIR, "TrayIcons.rc2"), "w", encoding="utf-8") as target:
        target.write("\n".join(lines) + "\n")
    print("ícones gerados em", os.path.abspath(ASSETS))


if __name__ == "__main__":
    main()
