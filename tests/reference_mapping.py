"""Small, dependency-free sanity check for the shader's pixel/clip mapping."""

WIDTH = 256
HEIGHT = 256


def source_pixel(x: int, y: int, translate_x: float = 0.0) -> tuple[int, int] | None:
    # Mirror the shader's pixel-centre -> NDC -> UV conversion.
    u = (x + 0.5) / WIDTH
    v = (y + 0.5) / HEIGHT
    ndc_x = u * 2.0 - 1.0
    ndc_y = 1.0 - v * 2.0

    rendered_ndc_x = ndc_x + translate_x
    rendered_uv_x = rendered_ndc_x * 0.5 + 0.5
    rendered_uv_y = 0.5 - ndc_y * 0.5
    if not (0.0 <= rendered_uv_x < 1.0 and 0.0 <= rendered_uv_y < 1.0):
        return None

    sx = min(int(rendered_uv_x * WIDTH), WIDTH - 1)
    sy = min(int(rendered_uv_y * HEIGHT), HEIGHT - 1)
    return sx, sy


def main() -> None:
    identity_mismatches = 0
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if source_pixel(x, y) != (x, y):
                identity_mismatches += 1

    moved = 0
    uncovered = 0
    for y in range(HEIGHT):
        for x in range(WIDTH):
            source = source_pixel(x, y, translate_x=0.10)
            if source is None:
                uncovered += 1
            elif source != (x, y):
                moved += 1

    print(f"Identity mapping mismatches: {identity_mismatches}")
    print(f"Translated pixels moved: {moved}")
    print(f"Translated pixels outside source frame: {uncovered}")

    if identity_mismatches != 0:
        raise SystemExit("FAIL: identity mapping is not pixel-exact")
    if moved < WIDTH * HEIGHT // 2:
        raise SystemExit("FAIL: translation did not move enough pixels")
    if uncovered == 0:
        raise SystemExit("FAIL: test did not exercise uncovered image edges")
    print("PASS: CPU reference mapping checks")


if __name__ == "__main__":
    main()
