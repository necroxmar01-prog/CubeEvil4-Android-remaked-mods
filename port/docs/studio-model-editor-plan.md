# CubeEvil4 Studio: model editor (custom models, skeleton, weights, textures)

DevJunior's request, 10.12.2026: "quisiera editar el modelo de dante pero esta vez me voy a encargar yo, nuestra
herramienta de estudio debería poder manejarlo, poder hacer modelos custom, editar texturas, etc. … debe poder convertir
y adaptar el esqueleto perfectamente y los pesos al nuevo modelo también, no deberían pasar cosas como en el réquiem que
tiene 2 picos en el pantalón por sus muslos que se mueven en direcciones contrarias y tampoco su arnés de la parte de los
hombros debe de deformarse y los hombros un poco más arriba y las manos si se van a reemplazar quitar las manos y poner
unas por defecto y poder ser editables las texturas en tiempo real de forma optimizada".

## Decisions (DevJunior, 10.12.2026)

- Textures: all four: colour per piece (hue, saturation, brightness, contrast), replace with a PNG, paint with a brush,
  shine / reflection off per piece. Seen on the model at once.
- Hands: when the model's own hands are taken off, the Studio offers a list (Leon's hands with or without gloves, of
  each outfit) to put in their place.
- Variants: one model can bring several (Dante: with the coat, without it); the Studio lets him choose per variant the
  outfit it goes to (pl00, pl08, pl09, pl10 …).
- Order: skeleton and weights first, the texture editor after.

## The test model: Dante (DMC3, XNALara `Generic_Item.mesh`, 224 bones, 48 parts)

XNALara's part names carry the variants: `+Group|Option.part` shown by default, `-Group|Option.part` hidden
(`+Clothes|Coat.coat`, `-Body|Arms Base.arms`, weapons in the hands or on the back, two swords). The first run of the
Studio's converter (host `studio_xps_check`, 10.12.2026) on it:

- every part taken, shown and hidden alike (the swords and guns in both hands, both swords on the back);
- "spine1" picked as `coat back middle 6` (a coat bone with "spine" in no name: the deepest of the spine-like bones);
- too large for the mods' place for the player even with 64-pixel textures (6.63 MB of 6.29 MB).

## Steps

1. ✅ (10.12.2026) **Import and variants.** Read the `+`/`-` groups as options: a variant = a choice per group (Dante: coat / no coat;
   weapons left out by default). Per variant the outfit it goes to. Cloth bones (coat, skirt, hair, strap) never stand
   for the spine. The texture size chosen by the room left, not failing.
2. (10.12.2026: shoulders done; the rest open) **Skeleton fit** (C++ of `skin_body_fbx.py --fit-body`): the body's heights mapped piece by piece onto Leon's joints
   (hips, knees, ankles, waist, chest, neck), the arms pivoted at Leon's shoulders; sliders: shoulders up/down, width,
   bulk (as `skin_tailor.py bulk`).
3. ✅ (10.12.2026) **Weights.** (also layers, hidden skin, both faces of open parts)
   - The crotch: no vertex between the legs follows one thigh against the other (Requiem's two points on the trousers):
     the inner thigh's weights blend towards the hips near the middle, the thighs never both on one vertex across.
   - Stiff accessories (harness, straps, belts, holsters, amulet): one rigid set of weights each, taken from the body
     under it (as `skin_tailor.py follow`), so they move with the chest and do not stretch.
   - Hands: the model's hand and finger vertices taken off; the chosen hands of the list joined at the wrist.
4. **Check in poses:** T-pose, walk, crouch, arm raised, aiming (the game's motions in the Studio's view).
5. **Texture editor:** per piece colour (shader uniforms, live), PNG replace, brush (CPU copy, only the changed
   rectangle sent to the GPU), shine off (the part's second texture slot off, as `bulk --matte`); written into the TPL
   when saved.

Each step: host check on Dante (both variants) and on the Leon Requiem model, renders from front, back and side in the
four poses; then the Studio APK by the CI. Not tested on the device until DevJunior runs it.

## Step 5, first part (10.12.2026): Edit › Model

DevJunior: "Adelante con el editor por favor" (he builds his own Dante out of pieces, a short red jacket and Leon's
trousers). The Edit tab's third mode, **Model**, works on the outfit on the view (a converted one, or a copy of a
disc's or a mod pack's outfit in the Studio's own files):

- the pictures its models draw, each with a thumbnail and the pieces that use it (the 8x8 greys of folded models left
  out);
- per picture: hue, saturation, brightness, contrast (live on the model: the viewer's textures replaced, then sent to
  the GPU again), **Shine off** (its parts drawn without their second texture, as `skin_tailor.py bulk --matte`; seen
  in the game only), **a picture of yours** in its place (scaled to its size, the colours still apply), **a brush**
  (painted on the picture: colours, size, strength, eraser; its own layer over the picture);
- **Save into the outfit** writes it in place (`PaintSave`: every picture keeps its size, format and mipmaps, so no
  other byte of the archive moves; CMPR, I8, IA8, RGB565, RGB5A3, RGBA8; pictures with a palette refused), **Save as
  .zip** makes a mod pack `<name>/em/plXX.drs`.

Host check `tools/test_studio_paint.cpp` (Dante pl08 converted): the coat's picture turned (hue, saturation,
brightness), filled by the brush, the holster's turned; the archive as long as before, only the picture's bytes
changed, read back within the format's own loss (mean 1.8..2.5 of 255); Studio view renders as asked.

Next in step 5: painting on the model itself (a touch on the model to the picture's place), and pieces of other
models (a head, hands, a jacket) put together.

## Step 5, second part (10.12.2026): Edit › Model › Pieces

DevJunior: "falta poder cambiar y editar partes … ponerle la camisa de Leon, editar los brazos, y aparte ponerle la
chaqueta, tiene que ser muy completo". His answers (10.12.2026): the arms both reshaped (sliders), replaced (another
model's) and cut (sleeves rolled or off); all of: taking parts off, putting on pieces of other outfits, the shape, no
part coming through another; pieces from the discs' outfits, outfits converted, and new models straight.

Done now (`PieceHide` / `PieceTake`, the C++ of `skin_graft.py --drop` and its graft):

- the outfit's models and their parts by colour picture, each **Take off** (its draws GX NOPs: no offset moves);
- **Put on**: an outfit to take from (Leon pl00/pl08/pl09/pl10 of the discs, any outfit converted in the session, a
  .drs on the phone), its parts picked (one model at a time), the place it goes to (the outfit's models the game
  draws: Body, Outfit, Costume, …; what is there is replaced; the same bones required); its pictures appended to the
  place's palette, the parts renumbered;
- each change written into the outfit's file at once (the pictures' edits first) and shown; **Undo** step by step; the
  size against the game's place for the player (6.00 MB).

Host check `tools/test_studio_pieces.cpp`: Dante pl08 without the coat (picture 21), Leon's pl08 body of the disc
(25 parts, 9 pictures) put on as the Outfit model (6): the Studio view shows Dante in Leon's shirt and trousers;
5.27 MB.

Next: what lies under a piece put on kept under it (Dante's chest through Leon's shirt: `skin_slim.py --inside`,
`--hide`), the shape sliders (arms, shoulders, chest, waist: `skin_tailor.py bulk`), sleeves cut, another model's
arms, new models (XNALara, FBX, Remake) as a source straight.

## Step 5, third part (10.12.2026): keep one under another

`cpp/studio_pieces.cpp` PushUnder (as `skin_slim.py --inside`): every position of a model within reach of another
model's surface (its triangles in the bind pose, a grid of cells) and not `depth` under it is moved there along the
cover's outward normal (the corners' normals decide outward). In place: only positions change. Edit › Model › Pieces:
"Keep one under another" (what goes under, under what, depth 6 mm, reach 40 mm). Host check
`tools/test_studio_under.cpp`: Dante (coat off) under Leon's pl08 body put on as model 6: 2799 positions moved, the
chest and the back under the shirt (reach 70 also took the back of the hair: 40 kept).

Also: a model to take is told by what it holds, not by its kind (device: "the piece taken is not a model" for a model
the list showed; the error now names the entry, its kind and size).

DevJunior asked: Dante without the coat and bare-chested — Convert's items: Clothes|Coat, Right Sleeve Base, Right
Sleeve Rip off, Body|Arms Base and Body|Right Arm on (host: converted, his torso and arms whole; the guns' holster is
part of the coat: Weapon Holster|Ebony / Ivory off too, or they float).

## Step 5, fourth part (10.12.2026): pieces added together, shape sliders

- DevJunior: "Al parecer no puedo añadir más de dos cosas" (on pl00 the game draws Body and Outfit: a second piece in
  Outfit replaced the first). `PieceAdd`: the place's model and the piece read back (`re4::SkinnedModel`: triangles by
  colour, positions, normals, uv, weights) and built as one model (`buildModel`), the parts' flags and other textures
  put back; Leon's models of 117 to 119 bones go together (the same bones as far as the shorter goes); a folded model
  in the place is replaced; at most 65535 corners. Pieces › "Add to what is there" (default) / "Replace it". Host:
  Dante with Leon's pl08 body in place 6, Leon's pl00 jacket added there: both drawn (8046 polygons, 5.70 MB).
- "de una vez implementa los deslizadores": `ShapeAdjust` (studio_pieces.cpp): each position moved by the bones it
  hangs on (the joints in the bind pose from the bone records): upper arms and forearms round their bones (factor),
  shoulders up and wider (mm, fading along the upper arm), chest round the spine (bone 2; not the neck), waist (0, 1,
  17), legs round thighs and shins. Pieces › "Shape" (sliders, "Apply shape", Undo). Host
  `tools/test_studio_shape.cpp`: bare-chested Dante with arms 135 %, forearms 125 %, shoulders +25 / +15 mm, chest
  115 %, waist 90 %, legs 110 %: rendered, the joints smooth.

## Step 5, fifth part (10.12.2026): sleeves cut, another model's arms, new models as a source

- `PieceCut` (studio_convert.cpp): a part's triangles on the arms beyond a point cut (`armAt`: a corner with half
  its weight or more on one arm's bones, 0 at the shoulder joint, 1 the elbow, 2 the wrist, by the closest of the
  two arm segments), the model rebuilt (`readBack` + `buildModel`, flags kept). Pieces › "Cut sleeves" (part, where
  the sleeve ends 0..200 %).
- `PieceAdd(…, armsOnly)`: only the piece's triangles whose corners all lie on an arm. Pieces › "Arms only".
- New models: Pieces › "Take pieces from a new model…" opens Convert (XNALara, FBX, RE4 Remake, GTA onto this
  character); the outfit converted shows among the sources; "Back to …" reopens the outfit being edited.
- Host: Dante's coat cut at 85 % (583 triangles), the bare-chested variant's arms added ("arms" in
  `tools/test_studio_pieces.cpp`): short sleeves with his arms, rendered.

## Step 5, sixth part (10.12.2026): layers, live size, the Studio in Spanish

DevJunior: "un sistema de capas para saber qué va abajo de qué … sliders para modificar los tamaños … en tiempo real
… que no se trabe … muy fácil de usar … en español"; the Studio follows the phone's language (his answer).

- Edit › Model › Pieces and layers, in four numbered sections: 1 Layers, 2 Size and shape (live), 3 Cut sleeves,
  4 Put on a piece of another outfit.
- Layers: the shown parts ("model:colour") top first; ▲ ▼ to order, Take off, tap to pick one. "Fit the layers":
  `ApplyLayers` keeps each layer under all the layers above it (`PushUnder`, the cover's own points excluded when both
  are parts of one model). The order is kept in the Studio while the outfit stays open; new pieces go on top.
- Size: `ShapePositions` (the shape of `ShapeAdjust` plus Thickness along the surface; only a picked layer's parts if
  asked); `shapePreview` shows it on the viewer at every slider move (bind positions swapped, skinned again, no file
  written); "Apply" writes it with `ShapeAdjust`.
- Texts: `res/values*/strings_studio.xml`, checked by `tools/check_studio_translations.py`. Done: tabs, Edit modes,
  the whole model editor. Next: the other tabs, then the native messages.
- Host check: `tools/test_studio_shape.cpp` (live view = file; `--layers`).

## Step 5, seventh part (11.12.2026): layers as garments, fitting, gizmo, the neck kept

- Layers are levels (1 the lowest): a garment's parts share one; ▲ ▼ move a part, "Out" leaves it out (the head and
  the hands start out: `PartRegions`). "Fit the layers": grow (default, `PushOver`: the upper level pushed out where
  the lower pokes through, at its points and its faces' corners, eased around, twice) or under (`PushUnder`).
- The gizmo of the animation editor on the picked part (move / turn / size with a middle cube), live; the placement
  is part of `Shape` (move, size, turn about the parts' centre).
- "Keep only the neck": `PieceNeck`.
- Host: `test_studio_shape --layers L:M:C,... grow gap reach`, `--place`, `--regions`; `test_studio_pieces neck`.

## Garments apart, the body's sliders for everyone (01.01.2027)

DevJunior: "tratar cada cosa del cuerpo como partes independientes … quitar zapatos, bufandas, playeras, pantalones",
"yo mismo editar proporciones del cuerpo tanto de Ashley como Leon y otros personajes".

- **Take apart** (`convert::PieceSplit`): a piece (one colour picture) taken apart where its surface is not joined.
  Left and right pairs stay together, so do the parts of a shoe, buttons and buckles; each garment gets a picture
  number of its own. The pixels are stored once (`buildTplFrom`) until one of them is painted (`withOwnPictures`).
- **Names**: the lists say what a part covers (`pieces::PartPlaces`: torso, arms, hips, legs, feet).
- **Sliders**: hips and calves added; `legs` are the thighs. Cloth, coat and hair bones go with the body's bone they
  hang from, so a skirt follows the hips (Ashley's skirt and belt lie in the model named "Outfit").
- **Chest, front only** (`Shape::pecs`): both sides of the chest forwards, rounded, the back left alone; placed by the
  shoulders' width, the same for every character; clothes over it go along.
- **Glutes** (`Shape::glutes`): the same at the back of the hips, placed by the thighs' joints; cloth hangs from the
  fullest point.
- **Fixed**: a model rebuilt by the Studio lost the face's shapes. A piece put on Ashley's model 6 (her head lies in
  it) ended her speaking and blinking. `readBack` and `modelOf` keep them.
- Shared pictures stay shared when room is given back (`thinTpl`) and are halved together (`PictureHalf`).
- Host: `test_studio_pieces split | paint`, `test_studio_shape --places` and the two new sliders.
