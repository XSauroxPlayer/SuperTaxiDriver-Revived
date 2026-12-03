# Super Taxi Driver: notes on the game and the port

## The discs

- **Italian CD, 1999.** A data track and five audio tracks (the music, tracks 2 to 6). `STDriver.exe` of
  2 November 1999 (PE time stamp `0x38270ef0`, MSVC with the static CRT). This is the build the port runs.
  The "English" ISO found online holds the same Italian build (plus a `d3drm.dll` and a starter): not a language.
- **European re-release, 2000 (Aludra).** `taxiprog/lang{eng,esp,frz,ger,nl}/stdriver/data1.cab`, one InstallShield 5
  cabinet per language (`tools/is5cab.py` unpacks them). Each language has its own executable, compiled again
  (time stamps `0x3980601c` eng, `0x39f9e90c` esp, `0x39fdbfe5` frz, `0x39d394dc` ger, `0x39f47772` nl): it uses
  `IDirect3DRM3`, waveOut, the music as `.mp2`, pictures as JPG, the texts in `DATA/Messages.txt`. Its textures
  have half the resolution of 1999, so the port takes only the language parts from it.

## How the game works

- DirectX 5: `IDirectDraw2`, `IDirect3D2` / `IDirect3DDevice2`, **`IDirect3DRM2`** (Retained Mode, `d3drm.dll`,
  absent on Windows 10/11), DirectSound, DirectInput 5, MCI `cdaudio` for the music. With the system's DirectDraw
  and Microsoft's `d3drm.dll` 6.1 it hangs with no window.
- Display modes: 320x200, 640x480, 320x240, 320x400, 16-bit.
- The game caps itself at 20 frames a second (`FUN_00405250(0x32)`, a busy wait of 50 ms per frame); its physics
  are tied to it.
- Keys are read with `GetAsyncKeyState(MapVirtualKey(scan code))`: test scripts send scan codes.
- The intro credits loop until Esc.

## The port

### ddraw.dll and d3drm.dll

`wrapper/src` started from the Red Ace Squadron wrapper (DirectDraw 1/2/4, Direct3D 2/3 on Direct3D 11, with a
software rasterizer). `d3drm.dll` is `rm/d3drm_fwd.c`: it forwards `Direct3DRMCreate` and the vector functions to
`ddraw.dll` (linker `/export:X=ddraw.RM_X`; a `.def` with forwarders failed to link).

Retained Mode (`wrapper/src/rm/`) implements only what the game uses, and draws through the game's own
`IDirect3DDevice2` with `D3DLVERTEX` (our lighting, fog in the specular alpha; the device transforms and clips):

- RM / RM2: CreateFrame, CreateMeshBuilder, CreateLightRGB, CreateTextureFromSurface, CreateDeviceFromD3D,
  CreateViewport, SetDefaultTextureColors/Shades.
- Device: SetBufferCount, SetDither, SetShades, SetQuality, SetTextureQuality, SetRenderMode.
- Viewport: Clear, Render, SetBack, SetField.
- Frame: AddLight, AddVisual, DeleteLight, DeleteVisual, DeleteChild, Get/SetPosition, Get/SetOrientation,
  SetSortMode, SetZbufferMode, SetSceneBackgroundRGB, SetSceneFog{Enable,Color,Mode,Params}.
- MeshBuilder: Load (with the game's texture callback, which makes colour-keyed DirectDraw surfaces), SetQuality,
  SetPerspective, CreateMesh.
- Mesh: Scale, GetBox, SetVertices, GetVertices, SetGroupColor (alpha = fade), GetGroupCount, GetGroup.
- `.x` files: all binary `0303`, templates Header, Mesh, MeshMaterialList, Material, TextureFilename, MeshNormals
  (12 files lack it), MeshTextureCoords. `tools/xdump.py` prints them.

Pitfalls found on the way: the texture callback is `__cdecl` (stack corruption otherwise); `IDirect3DRM2` has its
own reference count, and the game checks the value `Release` returns ("ERROR 1" grey box during loadings
otherwise); frames are released down to 0. The game's buffers hold at most 9 groups and 150 vertices per group for
the car meshes (crash deformation).

### High resolution

The game read the picture back from the GPU several times a frame, which kept the 3D at 640x480. All removed, with
the code patched in memory by `game.c` (each patch checks the original bytes first):

- `FUN_0040ae90` ("DDColorMatch") wrote a colour with GDI at (0,0) and read it back with Lock: the value only depends
  on the pixel format, so it is computed.
- `FUN_0040dac0` / `FUN_0040de30` laid sprites half see-through over the picture on the CPU: done on the GPU.
- Colour-keyed sprite blits and colour fills are done on the GPU; the present blit back buffer -> primary
  (`0x40f823`) is a GPU copy.

### Wide screens and draw distance

- `[display] widescreen` (Hor+): screen-sized GPU targets get extra columns on each side, from the window's shape
  (`present_wide_pad`). Full-width 3D viewports are widened and shifted; 2D blits, fills, text and uploads go to the
  4:3 middle; read-backs crop the middle; a whole-screen opaque blit clears the sides black.
- `[display] draw_distance`: `Viewport::SetBack` multiplies the back plane, the fog distance is divided by the same
  factor.

### Music and voices

- `cdaudio.c` parses the game's `mciSendStringA` commands and plays `music/trackNN.ogg` (stb_vorbis); the CD aux
  device is faked (`auxSetVolume` 0..60000 = the game's volume). The tracks are taken from the CD's audio tracks
  with ffmpeg, dropping the 2-second pregap.
- Silent voices: the loader `FUN_004163e0` locks each new sound buffer (`Lock` with ENTIREBUFFER at `0x4164a4`) and
  never unlocks it. `dsound_fix.c` undoes that lock (recognised by the return address `0x4164a7`).

### Languages (`lang.c`)

The 1999 executable plays every language; `[game] language` picks the files of the 2000 edition in
`lang/<code>/`:

- **Texts.** `FUN_0041c8e0` copies the Italian strings into 255-byte slots at `0x42a667`; slot i is line i of the
  2000 `Messages.txt` (checked one by one). It is replaced by a function that fills the slots from `Messages.txt`;
  five more strings are pushed directly by the code, and their `push` immediates are repointed. `<` and `>` become
  `(` and `)`, because the font draws them as a dot and a plus.
- **Letters.** The glyph function `FUN_004035f0` is called with the character + 1, and glyph numbers are cell + 1
  (15 cells a row, 7 rows). The Spanish and French `Font2.bmp` have é, è, à, ú, ó after `>`: our replacement maps
  them there when that font is current, and other accented letters to their plain letter.
- **Files.** `CreateFileA`, `LoadImageA` and `FindFirstFileA` of the game are redirected to `lang/<code>/` when the
  language has its own copy: voices (radio, passengers, intro), pictures and textures with writing.
- **Yes key.** The yes/no questions (`FUN_00401040`) accept scan codes `0x15` (Y) and `0x1f` (S, "Sì"); the `push 0x1f`
  at `0x40116a` becomes O for French and J for German and Dutch.
- `tools/build.py` rewrites the voices with a 44-byte WAV header: the 1999 loader reads the data size at offset 40,
  and some 2000 voices have an 18-byte `fmt` chunk (that crashed the German game). The loading picture of 2000 is a
  JPG and is converted to BMP.
- Two passengers (Human11, Human12) have the same recordings in both editions.
