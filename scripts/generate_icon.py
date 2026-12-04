#!/usr/bin/env python3
"""Generate a crisp multi-resolution Windows .ico icon for WinQuickTools."""

from pathlib import Path
from PIL import Image, ImageDraw


def draw_icon(size: int) -> Image.Image:
    # Draw at 4x supersampling for crisp anti-aliasing
    scale = 4
    s = size * scale
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    # Background rounded square with subtle vertical blue-slate gradient
    margin = int(s * 0.06)
    radius = int(s * 0.22)
    mask = Image.new("L", (s, s), 0)
    mask_draw = ImageDraw.Draw(mask)
    mask_draw.rounded_rectangle(
        [margin, margin, s - margin, s - margin], radius=radius, fill=255
    )

    grad = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(grad)
    top_col = (37, 99, 235)     # #2563EB
    bot_col = (15, 23, 42)      # #0F172A
    for y in range(margin, s - margin + 1):
        t = (y - margin) / max(1, (s - 2 * margin))
        # Nonlinear blend to keep top bright and bottom deep
        t2 = t * t * 0.85 + t * 0.15
        r = int(top_col[0] * (1 - t2) + bot_col[0] * t2)
        g = int(top_col[1] * (1 - t2) + bot_col[1] * t2)
        b = int(top_col[2] * (1 - t2) + bot_col[2] * t2)
        gdraw.line([(margin, y), (s - margin, y)], fill=(r, g, b, 255))

    img.paste(grad, (0, 0), mask)

    # Subtle outer highlight border
    border_w = max(2, int(s * 0.025))
    draw.rounded_rectangle(
        [margin, margin, s - margin, s - margin],
        radius=radius,
        outline=(96, 165, 250, 180),
        width=border_w,
    )

    # Shield drawn cleanly via concentric outer + inner polygons (no seam notch)
    cx = s * 0.5
    outer_shield = [
        (cx, s * 0.17),
        (s * 0.79, s * 0.27),
        (s * 0.75, s * 0.57),
        (cx, s * 0.84),
        (s * 0.25, s * 0.57),
        (s * 0.21, s * 0.27),
    ]
    inner_shield = [
        (cx, s * 0.24),
        (s * 0.72, s * 0.32),
        (s * 0.69, s * 0.55),
        (cx, s * 0.76),
        (s * 0.31, s * 0.55),
        (s * 0.28, s * 0.32),
    ]
    draw.polygon(outer_shield, fill=(248, 250, 252, 245))
    draw.polygon(inner_shield, fill=(15, 23, 42, 230))

    # Inner quick-bolt symbol in bright sky cyan (#38BDF8)
    bolt_pts = [
        (s * 0.55, s * 0.32),
        (s * 0.38, s * 0.53),
        (s * 0.51, s * 0.53),
        (s * 0.45, s * 0.70),
        (s * 0.62, s * 0.48),
        (s * 0.49, s * 0.48),
    ]
    draw.polygon(bolt_pts, fill=(56, 189, 248, 255))

    return img.resize((size, size), Image.Resampling.LANCZOS)


def main() -> None:
    out_dir = Path(__file__).resolve().parent.parent / "assets"
    out_dir.mkdir(parents=True, exist_ok=True)
    ico_path = out_dir / "app.ico"
    png_path = out_dir / "icon-256.png"

    sizes = [16, 24, 32, 48, 64, 128, 256]
    images = [draw_icon(sz) for sz in sizes]
    images[-1].save(png_path, format="PNG")
    # Save multi-resolution ICO with largest as base and append_images
    images[-1].save(
        ico_path,
        format="ICO",
        sizes=[(sz, sz) for sz in sizes],
        append_images=images[:-1],
    )
    print(f"Generated {ico_path} and {png_path}")


if __name__ == "__main__":
    main()
