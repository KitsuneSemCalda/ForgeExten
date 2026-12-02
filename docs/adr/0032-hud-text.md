# 0032. Text on the screen: a HUD from an embedded font

- Date: 2026-12-01
- Status: approved in part (the user chose `stb_truetype` with an embedded font and Liberation Sans Regular; the Lua form and the placement are mine and reversible), implemented and tested offscreen. The text was not seen in a window: the offscreen frame shows lit pixels where the letters go and the validation layer says nothing.
- Lifts the limit of [ADR 0012](0012-rendering.md) and [ADR 0024](0024-roles-and-choices.md) that the engine draws no text.

## Context

An action game shows life, items and messages on the screen. The window drew only models and cubes.

## Decision

- **Font.** Liberation Sans Regular 2.1.5, SIL Open Font License 1.1, from the official release (`assets/fonts/`, with its license and `PROVENANCE.md` that records the source, the hash and the checks). It is embedded unmodified in the executable with the license text, and `ForgeExten licenses` prints the notice the OFL asks to go with each copy. The file in the Arch package differs from the release, so the release is used.
- **Letters.** `render::Font` bakes Latin-1 (32 to 255) at 32 pixels into one 512 by 512 bitmap with `stb_truetype` at boot. Text is UTF-8; what is not Latin-1 becomes `?`. `layout` returns two triangles for each visible letter, in clip space, and stops at a limit it is given, without growing the vector.
- **Drawing.** `Renderer::use_font(font)` uploads the bitmap and builds a second pipeline: the same layout, no depth test, alpha blending, and new shaders (`text.vert`, `text.frag`). `draw(instances, camera, text)` copies at most `max_text_vertices` (12 288, 2048 letters) into a buffer made at that call and draws them last. Without `use_font`, text is left out. No allocation in the frame.
- **Content.** `register.hud(name, { entity, lines })`, one per game: 1 to 8 lines, written like messages (`{field}`, `{field%}`), about the first entity, by index, of the type, which needs a machine. `Game::hud_entity()` finds it; the window writes the lines at the top left, 24 pixels tall, over a shadow, each frame.

```lua
register.hud("demo:hud", { entity = "demo:hero", lines = { "Vida {hp}", "Ouro {gold}" } })
```

## Alternatives

| Option | Not chosen because |
| --- | --- |
| `stb_easy_font` (recommended): no font file, no new dependency | The user chose a real font; the result is ugly and ASCII only |
| `SDL3_ttf` | A new dependency (and FreeType), and the engine owns its Vulkan |
| One bitmap texture for each line made on the CPU | A texture per line to upload each frame; one bitmap of letters is uploaded once |
| Text as instances of the model pipeline | That pipeline has no blending and no way to say which part of the bitmap an instance shows |
| Noto Sans | Larger for no gain here |

## Limits

- Latin-1 only, one size baked, drawn smaller or larger by scaling: large text is blurry or blocky.
- One font, no bold, no wrapping, no alignment other than the top left.
- The HUD is about one entity of one type, and the text cannot change color or place from content.
- Letters are lit by the picture's alpha only: no outline besides the fixed shadow.
- The font adds about 410 KB to the executable and to the repository.
- Skills are embedded as arrays of `char`, so a `SKILL.md` must be ASCII (found out while writing the HUD skill text).

## Tested

`tests/render/test_font.cpp`: the bitmap has coverage; a letter is two triangles and a space none; screen positions become clip space; Latin-1 accents and a three-byte character; widths; the limit; the license text. `tests/render/test_render.cpp`: offscreen, text is not drawn before `use_font`, then yellow letters appear and the corner stays the clear color, the same text twice gives the same picture, no text gives none again, text past the limit does not break the frame, and the validation layer reports nothing. `tests/runtime/test_hud.cpp`: the first entity by index and its values, the next when it goes, the boot errors.

## Revisit when

- text must change size, color or place from content, or a game needs more than a corner;
- another font or more than Latin-1 is needed (then a bitmap per size, or signed distance fields);
- the executable's size or the license notice becomes a problem.

## Sources

Read on 2026-12-01.

- [Liberation Fonts 2.1.5](https://github.com/liberationfonts/liberation-fonts) and the [SIL OFL 1.1](https://openfontlicense.org/open-font-license-official-text/): the license text is the one the release ships.
- `stb_truetype.h` v1.26 of the `stb` package the project already uses (public domain or MIT): `stbtt_BakeFontBitmap`.
