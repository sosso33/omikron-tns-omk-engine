# The enhancements, pictured

What each option adds over the faithful default, and its limits. The flags and
ini keys are in [`todo/enhancements.md`](../todo/enhancements.md); the
remaster is a separate tier, in [`remaster/`](../remaster/README.md).

The enhancements are everything the original never did, and all of them are
off unless asked for (`todo/enhancements.md`). In each pair **the left is the
faithful default and the right the enhancement**; crops are enlarged with
nearest-neighbour scaling.

![Default against --enhance-all](images/enh-all.png)

**Everything on** (`--enhance-all`): 4x MSAA (the most an M1 offers when 8x is
asked for), trilinear filtering with 16x anisotropy, mapped shadows, per-pixel
lighting, text scaling, a filtered interface and no draw-distance cap. The
shadow is the biggest change. Supersampling is not part of `--enhance-all`; it
is asked for by name.

![Blob shadows against mapped shadows](images/enh-mapped.png)

**Mapped shadows** (`--shadow-quality mapped`). The original lays soft discs
under a fixed set of bones; this is a real shadow map, cast from the set's own
lamp nearest the player, characters only. *Limits:* the set casts nothing,
because its shadows are already painted into its vertex colours; one light at
a time; a 220-unit slab around the player, outside which bodies cast nothing.
The crowd keeps its blob.

![No anti-aliasing against 4x MSAA](images/enh-aa.png)

**Anti-aliasing** (`--aa 4`, MSAA), crop x3: geometry edges are smoothed — the
roof line and the lamp post. *Limits:* MSAA samples only triangle edges, so
cut-out textures (grilles, railings) and texture detail stay aliased; that is
what supersampling is for. Not on the Vita, whose vitaGL refuses it.

![No anti-aliasing against 4x supersampling](images/enh-ssaa.png)

**Supersampling** (`--ssaa 4`), crop x3. The frame is drawn 4x larger each way
and averaged down, which reaches the cut-out edges and texture shimmer MSAA
cannot: compare the window bars and the grille. *Limits:* by far the most
costly — 16 times the pixels at 4x, which is why `--enhance-all` leaves it
out — and it softens the artists' own texture detail.

![Bilinear against trilinear with 16x anisotropy](images/enh-tri.png)

**Trilinear filtering and 16x anisotropy** (`--filter trilinear --anisotropy
16`), crop x2. The original shipped one texture level and no mipmaps, so
distant walls shimmer as the camera moves; mipmaps steady them. *Limits:*
distant detail goes softer, and small bright sprites lose intensity with
distance — the lamp flares on the left are visibly dimmer. A still frame
cannot show the shimmer it removes. Anisotropy is refused on the Vita.

![Per-vertex against per-pixel lighting](images/enh-pp.png)

**Per-pixel lighting** (`--lighting perpixel`), crop x3. The engine's own light
law — the set's lamps falling on a body — evaluated per pixel instead of per
vertex, so a lamp's pool no longer bends across a low-polygon arm in flat
facets. *Limits:* subtle by design; the law is unchanged, so it matters only
where a light's edge crosses a body. The sets are not relit: their light is
painted in, and adding the lamps again would double it.

![Native glyphs against scaled text at 1600x1200](images/enh-text.png)

**Text scaling** (`--text-scaling fit --ui-scaling linear`), whole frames at
1600x1200. The original moves the interface's coordinates with the resolution
but draws every glyph at its native size, so the subtitle shrinks as the
display grows (left); `fit` scales the glyphs with the layout and sharpens the
filtered edges. *Limits:* the glyphs are the 1999 bitmaps, enlarged and
sharpened, not redrawn.

**Not pictured, because a still cannot show them:** 60 fps (`--framerate 60`)
and bodies smoothed between keys (`--smooth-anim`); an unlimited draw distance
(`--clip 0`), which buys nothing measurable at the option's 200 m maximum,
since no shipped set has a sightline past it; fitted shadows
(`--shadow-quality fitted`), identical on a flat street and different only on
stairs and slopes; and the shoot radar in every arena (`--radar always`).
