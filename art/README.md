# Making the faceplate

These are original Ayaori parts, not extracted console or game assets.
The scripts, mesh design and generated renders are GPL-3.0-only. Text uses
Noto Sans Display Bold and Bold Italic (SIL Open Font License 1.1); the
finished scene converts lettering to geometry and embeds no font file.
To regenerate, install Blender 4.3.2 and point NOTO_DIR at the local Noto
directory if it is not /usr/share/fonts/truetype/noto.

    blender -b --factory-startup -t 3 --python-exit-code 1 --python art/model.py -- --out build/art --samples 96 --size 1500

The saved .blend opens on the Studio camera. The studio values collection
is present only to illustrate an example setting. The Live panel camera
looks straight down on the physical front; hide that collection and enable
transparent film to reproduce the unlabelled face. The generator does this
automatically: deploy chassis.jpg (1440×624) in Resources. The host clips
the shell outline, draws moving indices and values, and handles input.
chassis.png is the corresponding larger RGBA asset for art workflows.

Use --view source to save the model without waiting for a render. --view
studio and --view face limit a render to one of the two cameras.

Build reference: Blender 4.3.2 and Noto Sans Display 2.003 (copyright
2015 Google Inc., SIL Open Font License 1.1). Checksums of the locally
installed build inputs, not redistributed font files:

    1640ba8acb852d9e00406e166d1fc0cedd62a4c20342fd92f1f6dbc7baa61de2  NotoSansDisplay-Bold.ttf
    8f0fd329ff81a2469b95b95ee3b3c2b069e7cdec633f41b77174bf23a144ac81  NotoSansDisplay-BoldItalic.ttf

The release JPEG omits Blender comment metadata. This does not re-encode
the image. The generator suppresses the build path in new renders.
