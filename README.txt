ns2dig - Nintendo Switch 2 game RomFS extractor and browser

DEMO
    The "demo" folder beside ns2dig.exe is a tiny made-up world (an island with a mountain in a sea) in the file
    formats ns2dig reads, for trying the app without a game dump. Scan the demo folder like a dump; see
    demo\README.txt. Nothing in it comes from any game.

SETUP (once)
  1. Install Python 3 from python.org (tick "Add python.exe to PATH").
  2. Python 3.14 or newer: nothing else to install (zstd support is built in).
     Python 3.13 or older: in a command prompt run  pip install zstandard
  3. Keep ns2dig.exe and ns2dig.py in the same folder.
  4. Optional, for newer games (e.g. Nintendo Switch Sports Resort): their exefs\main is compressed with
     ZBIC. To decode it, run  pip install zbic  (a separate open-source package, not part of ns2dig).
     Without it, main.json only has the file's header and a note.

UPGRADING FROM "NS2DIGGER" (or "ALSARC DUMP")
  Unzip into your existing ns2digger folder, then delete the old ns2digger.exe and ns2digger.py
  (the folder itself can be renamed to ns2dig if you like). On first start ns2dig copies
  ns2digger.ini (or the older AlsarcDumpGUI.ini) to ns2dig.ini - your scans, paths and recent
  searches - and keeps using the output and search_cache folders next to it.
  Scan from a command prompt with
  py -3 -u "D:\Downloads\Emu\ns2dig\ns2dig.py" "<game dump>" "<output folder>"

BOOKMARKS
  The "Bookmarks" button (next to "File types") opens a menu of highlights per kind - 3D, Video, Audio,
  Textures, Layouts, Fonts, Lighting, Events, Other - for the game in the open scan (a few built-in ones for
  Mario Kart World and Donkey Kong Bananza, plus your own). Click one to go to it in the tree.
  The star button left of "Open JSON" bookmarks whatever is shown (filled star = already bookmarked; click
  again to remove it - built-in ones too). Bookmarks are kept in ns2dig.ini per game, not per scan, so they
  survive re-extracting and are shared by every scan of the same game. The game is recognised from the
  scan's files (other games: by the program id in exefs\main.npdm), whatever the scan is called.
  Donkey Kong Bananza's built-in 3D bookmark is the DK Island map (StageData\IslandLevelStage, first in the menu;
  it replaced the Hilltop Layer map, which is taken out once). Every other layer is in its sublayer box.
  (.375) More built-in DKB bookmarks, all from the update (updates\458752\romfs): 3D - Pauline (after Donkey Kong),
  Crockoid (Zain); Video - Grab, Kong skill; Audio - Title music (Zn_Title), Pauline Banana!; Textures - Acid;
  Layouts - Boot in, Map in; Fonts - Pic font (PictColor), Keys (NinDev-HardKey); Lighting - Arena, Default;
  Events - Chip exchange shop, Squawks, Cranky Kong boss rush; and 3D - Elder Kong statue (FigureElderKong, only in
  the DLC: dlc\040074a01bf13001\0\romfs). Donkey Kong (no clothes) is taken out once. Your DKB
  bookmarks that opened the base\romfs copy now open the update's copy (when the update has that file), once. And a
  bookmark you add with the star now opens exactly the copy you starred (before, a file the update and base both have
  was saved in a way that opened base's).
  (.429) Pokémon Legends Z-A is known by its Lumiose City field scene, with built-in bookmarks from the update
  (updates\393216\romfs): 3D - Lumiose City (the whole city: world\ik_scene\field\area\t1\sub_scene\field_\
  field_0.trscn), Pikachu (pm0025_00_00); Audio - Music (BGM.bnk), Pokémon cries (PM_VOICE.bnk); Textures -
  Pikachu's body, Lumiose roof tiles; Layouts - Title menu, Pokédex; Fonts - Menu font (Rodin), Numbers font (DIN
  bold); Other - Every Pokémon's model files (poke_resource_table.trpmcatalog), Pikachu's settings (.trpokecfg).
  Lighting - Mega Evolution area (env_mega_area: sky, sun, fog), Inside Quasar (env_t1_b_quasar: its point and spot
  lights); Events - Pikachu's attack (attack01: cry, whoosh, effect), The player running (run01: footsteps).
  None for Video: the scan found no video files in this game (.trbik is a skeleton's IK settings - the legs and
  feet of each character - not a Bink video).
  (.429) Lighting viewer: Pokémon Legends Z-A .trlgt files (light\env\..., light\spl\... for cutscenes). Each
  element - Global (colour grading), Sky, Fog, Probe, Directional (sun), Ambient, light presets dir_0-7, rim lights,
  point and spot lights - is listed with its place (scale, rotation, position), numbers and colours (swatches; the
  4th number of a colour is its intensity - OUR reading; "(animated)" where it changes over time). The other .trlgt
  files of the same folder are listed too, so e.g. a cutscene's cuts (spl_ev_d004, _c01, _c04) can be compared
  element by element. The preview draws its sky, fog, sun and main light colour.
  Events viewer: .traef animation events - the events an animation starts at its frames (sounds, Pokémon cries,
  particles, settings for the character or AI), by frame, with the joint and settings, and a timeline strip
  coloured by kind; the other animations of the same folder are on the left. OUR reading.
  (.430) Pokémon Legends Z-A fonts and layouts open: the Font viewer and Layout viewer read just the one file they
  need from inside data.trpfs (before, they tried to read the whole many-GB archive and failed - "error 0" for fonts,
  "Loading..." for ever for layouts). The main window's previews of those files work again for the same reason.
  Bookmarks changed: Audio - "Music - a 60-second piece" and "Pikachu's cry" (both streamed from Stream.pck: BGM.bnk
  and PM_VOICE.bnk only hold the first 0.1-0.3 seconds of each sound); Textures - "A story scene picture" and "A
  Pokémon icon (ob0009)" (the model textures are near-white because the game's shaders colour them). The old four
  are taken out once. The Events window's title now follows the animation picked on the left.
  (.431) The "Pikachu's cry" bookmark now opens the Pokédex cry (Stream.pck\sfx\814768340.wem: the INDEX voice type of
  PLAY_PV_0025, the one the game picks by default). Like Legends: Arceus, the game uses Pikachu's original Game Boy-style
  digitized cry, not the anime voice - so it buzzes; that is the sound, not a decoding fault (the PTADPCM decoder matches
  vgmstream's). The .430 one (236433966) was another of Pikachu's voice sounds and is taken out once.
  (.431) Walk the city: Pokémon Legends Z-A's city scene (e.g. the Lumiose City bookmark) can be walked in first person
  - tick "Walk the city" in the 3D view's panel, click the view, WASD and the mouse, Space to jump (twice to fly), Shift
  to run, C for collisions, Esc to stop. The same controls, sliders, warp boxes and save point as Walk the world / Walk the
  layer. Everything shown is solid (the sky and far landscape aren't); your height starts at 1.6 m (the game's sizes are
  metres - OUR reading); falling out of the city puts you back at the start.
  (.432) Walk the city starts in the street 80 m south of Prism Tower, facing it (not on the tower's top), unless you
  have a save point there.
  (.433) Walk the city: falling out of the city puts you back in that street (not on the tower, even with a save
  point); stopping the walk no longer shows the (world / layer) Resolution slider; "-0 above the ground" shows as 0.
  (.434) Walking a DKB layer or the city: press I to see what's in the middle of the view - the model (its list entry),
  its texture (or "none") and the exact x, y, z of that spot, also copied to the clipboard. For naming faults.
  (.435) Pokémon Legends Z-A scenes (the city): right-click the 3D view - Copy coordinates, or List placed objects near
  here (30 m or 100 m): every placed model near that point, nearest first (measured to its box), with its model file, where
  it's placed, its box and the scene file that placed it; the surface clicked first. While walking: N lists them around
  the spot in the middle of the view. I now also says which placed model file it is and the texture spot (u, v).
  (.436) Shop holograms are no longer white: the IkHologram materials (the boutiques' bag and T-shirt signs, the
  restaurants', the Pokémon Centre's signs, the tournament boards - ~50 models in Lumiose) take their picture from
  AlbedoColorMap, which is now read. Drawn solid - the game's hologram look (scan lines, dither, outline, glow) is left
  out (OUR reading). Plain white awnings stay white: checked with I - they use a white part of their building's texture.
  (.437) Scenes: a placed model with an animation beside it (<model>_anim.tranm) is placed in that animation's first
  frame, as the game starts it - the Pokémon Centre's hologram showed its four items (Revive, spray, Potion, Poké Ball)
  piled on one spot in the bind pose; the game shows one at a time. OUR choice of frame. The info box counts them.
  (.438) ...including models whose parts hang whole on skeleton nodes (no per-vertex weights - the hologram's items hang
  on scaling_grp_* nodes, shape "X_shape" on node "X"): the skeleton is read and each part moved by its node at that
  frame (only for models with an _anim.tranm beside them). The hologram's outline shells (…holo_outline: a thin cyan
  rim in the game, a solid cyan skin here that hid the red and white Poké Ball) are left out and counted.


EXTRACT
  Choose a RomFS folder, the top folder of a dump, or a NUP file (.nup) - Browse asks which (base, updates and
  dlc are all scanned into one tree),
  type a scan name (e.g. "Update" or "DLC"), click Extract. Each scan is saved in
  output\<scan name>\ next to the EXE.
  While extracting, the Extract button becomes Stop: it finishes the current file and stops,
  keeping everything extracted so far (forced after 10 seconds if a file takes too long).
  Each scan's log and summary is saved as _extraction_log.txt in its folder; the "Scan log"
  button (next to Open scan) shows it again for the scan that's open.
  Every game file becomes one .json file; archives (.alsarc.zs, .pack.zs, .sarc.zs...)
  become folders. Each format the tool understands is decoded into readable JSON (see
  the list of file types below); anything not recognised gets a short note with its type.
  Switch executables (exefs/main etc.) are decompressed and every readable text string
  is listed with its memory address in <name>.json - search it like any other file.
  Tip: extract base game, update and DLC as separate scans.

NUP FILES (.nup)
  A NUP file (github.com/a55uka/nup: one file holding a game's base, its updates and its DLC, already decrypted) is
  read in place - there's no need to unpack it first, and it stays unchanged. Inside, the app sees the same layout as
  an unpacked dump: base\..., updates\<version>\..., dlc\<title id>\<n>\... - so scans, 3D views and everything else
  work as with a dump folder. Version 1 of the format is read (files stored raw or with zstd).
  Our choices, not the format's: the folder names above are the layout the format's own packer reads and its unpacker
  writes (n counts a title's DLC from 0); names match without regard to case, as Windows file names do; the archive's
  table-of-contents checksum isn't checked (every offset and size is checked against the file instead). When the app
  opens a file inside the archive it unpacks just that file into a temporary file (in %TEMP%\ns2dig_nup) that Windows
  deletes when the app closes it. The spec's table of record fields puts the 64-bit fields of the package and file
  records off their natural boundaries; real .nup files (made by the format's tools) have them on natural boundaries
  (a file record: name, size, data offset, stored size, SHA-256, codec). Real files are read that way first, and files
  laid out exactly as the spec's table second - whichever makes every record check out.
  A NUP also holds the package's own files beside exefs and romfs, which are read too: control\control.nacp (game
  details: name and publisher in each language, version, IDs), meta\*.cnmt (the content list: whether the package is
  the game, an update or DLC, its title ID and version, and the content archives it was made of - laid out like a Switch 1
  content meta, so the content-type names are the Switch 1 ones), logo\ pictures (PNG, and the GIF startup animation:
  frames and length are listed; the Textures button shows its first frame) and the legal / support pages' PNG and JPEG
  pictures (Textures button).
  "Open ROM" on something inside a NUP: Explorer can't look inside the archive, so that file (or folder) is unpacked
  into a temporary folder that mirrors its place in the archive (%TEMP%\ns2dig_nup\open\<archive name>\...) and shown
  there; a folder over 200 MB asks first. The temporary folder is emptied when ns2dig closes.

BROWSE
  The tree on the left shows the current scan; click a file to view its JSON.
  To switch to an earlier scan, pick it from the Scan name list.
  Each extraction (from build .170 on) remembers its game folder: picking a scan fills in the folder it was
  extracted from, and browsing to a game folder opens its scan (the most recent one if it was extracted more than once).
  "Show in Explorer" opens the scan's folder.
  Click a folder (or the scan name at the top) to see its contents as a plain-text
  tree you can copy (click the text, Ctrl+A, Ctrl+C). Long file lists are shortened
  to 12 files per folder plus a summary; tick "List every file" to show them all.
  Right-click a file or folder in the tree, or a search result, to copy its full path,
  copy its path within the scan (e.g. Pack/Actor/X.pack.zs/...), or show it in Explorer.
  "Open folder" (above the viewer) opens the folder containing the file being shown.
  Double-click a file (in the tree or the search results) to open its viewer straight away -
  the same one its button above the viewer opens: 3D view, Play, Textures, Layout or Font.
  Go to a path: paste a path in the box above the tree and press Enter (or click Go).
  It accepts a full path, a path within the scan (forward or back slashes, with or without
  .json), a line copied from the search results or a folder listing, a path inside a romfs
  folder (e.g. Pack/Actor/BananamondEmerush.pack.zs) or a game path such as
  Work/LevelInfo/Lake.ss__LevelInfo.gyml. If the whole path doesn't exist it goes to the
  nearest folder that does, or finds the file by name.

RE-EXTRACTING A SCAN
  Extracting into a scan name that already exists asks what to do with the old one:
  "Replace it" moves the old folder aside instantly and deletes it in the background while
  the new extraction runs (much faster than deleting it in Explorer, which uses the Recycle
  Bin); "Overwrite in place" just writes over it, leaving behind any files the new
  extraction doesn't produce. If the app is closed before the old folder is gone, it carries
  on deleting it the next time it starts (those folders are called output\_deleting_...).

SEARCH
  Type a word, value or file name and press Enter. Matches across all JSON files
  (and file names) appear under Results; click one to open the file at that line.
  Tick "Only in selected folder" to search just the folder selected in the tree (and its
  subfolders); if a file is selected, its folder is searched. Otherwise the whole scan is searched.
  Wildcards: * = any characters, ? = one character, e.g. Hill*Parts3? or ToolType*Sketchup.
  A pattern matches anywhere in a line or file name (never across lines).
  F3 = next match in the open file, Ctrl+F = search box. Search shows up to 20,000 matches.
  A progress bar next to the Results label shows how far the search has got (Stop cancels it).
  "Copy all" (or right-click a result > Copy all results) copies every result as text.
  The search box is also a drop-down: click its arrow to pick one of your last 25 searches.
  Finished searches are saved for each scan (in search_cache\<scan name>\ next to the EXE),
  so running the same search again - same text, Match case and folder - shows the results
  straight away. A scan's saved searches are deleted when you extract that scan again;
  right-click a result > "Search again" to refresh them by hand. Stopped searches aren't saved.

RIGHT-CLICK MENU (TREE AND SEARCH RESULTS)
  JSON section: copy the output file's full path or its path within the scan, show it in
  Explorer, or ZIP it. Game Dump section: the same for the original file in your game dump
  (copy its Windows path, show it in Explorer, ZIP it). For a file that was inside an archive
  (e.g. a .bgyml inside a .alsarc.zs) these act on that archive - the heading says which.
  With several search results selected, both ZIP items take all of them (the Game Dump one
  zips their originals, each archive once). Greyed out if it can't be found; "Locate the game dump folder..." lets you point to the dump.

FILE TYPE FILTER
  (.400) Click the build number at the bottom right to check GitHub for a newer release: if there is
  one, ns2dig offers to download it (ns2dig.zip opens in your web browser); otherwise it says you have
  the latest version. It only contacts GitHub (api.github.com) when you click.
  Click "File types" above the tree to show only some kinds of file - e.g. tick bars and bwav, or
  click "+ Sounds" / "+ 3D" / "+ Text". The tree, the folder view and the search results then only
  show those files, and folders that don't contain any of them are hidden. Double-click a type to
  show just that one. Click a column heading to sort by it (again to reverse).
  "Show all types" turns the filter off. A file's type is its extension
  (".zs" ignored); the files of a voxel terrain part count as "voxel terrain".
  (.398) "What it is" now covers Ocarina of Time, Super Mario Bros. Wonder, Star Fox and Yoshi and the
  Mysterious Book's types too; "+ Sounds" also ticks bnk / wem and "+ 3D" bphnm / bphcl / bfres.
  "Copy list" copies the whole list (type, files, what it is) as text.
  The first time you use it on a scan it lists every folder to find the types (a few seconds to a
  minute for a full dump); that is saved with the scan's search cache and redone after re-extracting.

ZIP FILES
  Shift+click and Ctrl+click results to select several (Ctrl+A in the results selects all),
  then right-click > "Create ZIP of the selected results' files". Each file goes in once,
  keeping its folders within the scan. You'll be asked where to save the ZIP.
  Right-click a folder in the tree > "Create ZIP of this folder" to zip it with everything
  under it, or right-click a file > "Create ZIP of this file". With a file-type filter on, a
  folder ZIP only takes the files of the chosen types (the menu says which).
  While a ZIP is being made, a "Stop ZIP" button appears next to Extract (also in the
  right-click menu); stopping deletes the unfinished ZIP. Closing the program stops it too.
  Bulk ZIP (button right of Bookmarks): paste file paths, one per line - full paths, paths within the scan
  (base\romfs\...), with or without .json, folders too - then:
    "ZIP JSON"  their JSON files from the scan's output folder
    "ZIP ROM"   their original files from the game dump (a file that was inside an archive: the archive)
    "ZIP both"  both, in folders JSON and ROM
  With several items selected in the file tree (Shift / Ctrl click), right-click > Create ZIP (JSON or ROM) ZIPs them
  all, the same as pasting their paths into Bulk ZIP (.367).
  Lines that aren't paths (headings such as "Send JSON") are ignored. Paths that can't be found are listed when
  the ZIP is done; everything else is still zipped.

OTHER FORMATS
  .bnvib   HD Rumble vibration patterns: sample rate, length in seconds, loop points
  .bfttf / .bfotf  fonts (Nintendo-obfuscated TTF/OTF): font name, style and the XOR key
  .glsl and other text files: the text itself, one line per entry (searchable)
  .bnsh    compiled GPU shaders (each layout archive's bgsh\__ArchiveShader.bnsh, NVN): the number of
           compiled variations, and for each distinct interface which variations use it and what the
           vertex and pixel stages take and give - inputs (aPosition, aTexCoord...), outputs, textures
           (uTexture0...) and constant buffers (uDropShadowBlur...) with their slots - plus each
           variation's code size. The GPU code itself can't be turned back into source. (Some archives
           also hold a custom shader's original GLSL source, e.g. 2PCursor's 2PCursorGauge.glsl.)
  .sharcb  the engine's shader archives (Lib\agl, Lib\gsys, Shader\Project...): each program's
           stages and options (e.g. RENDER_PASS 0-3), how many variations that makes, per stage its
           uniform blocks, storage buffers, inputs/outputs, uniforms and textures, and for every
           option combination which compiled shader it uses (identical ones are numbered once).
  .bfsha   material shader archives (e.g. Shader\Project...\SilverStarMaterial...bfsha): each shading
           model's static and dynamic options with their choices and defaults, vertex attributes,
           textures, uniform blocks (with every uniform's offset) and each program - the options it
           sets away from default and its code size per stage.
  .gsh     old Wii U shaders (Gfx2, in Lib\gsys): attributes, uniforms, uniform blocks and textures.
  .pck     agl_ndsr.pck (NDSR): its vertex / fragment / compute shaders and data buffers - looks like
           a small neural network, probably the image upscaler.
  .baglmf  UI\MultiFilter: the blur filter chains behind menus and text (BgBlur, PauseBgBlur...):
           the steps switched on (shrink, blur, enlarge, colour correction) with their settings.
  .bin     Lib\sead\primitive_renderer\*_shader.bin: the debug-shape shaders. These keep readable code:
           the Switch 1 file its NVIDIA assembly, the Switch 2 file its SPIR-V (disassembled, with the
           original names such as BlockWVP and ColorRate).
  .bagst   Sound\Group\GroupSetting: the sound mixer - every sound group in its tree (Root/SeRoot/3D/
           Player...) with volume and the buses it feeds (Main, IndirectSound, FinalMix), the 117
           duckers (which groups get quieter while another plays, e.g. NPC talk lowers BGM to 0.6),
           which groups each pause type stops, and filter tables.
  .belnk / .bslnk  ELink2 / SLink2 (xlink2): which effects (or sounds) each actor plays. 2,812 users
           (KongStyle, DonkeyKongHelmet, CityLevelDecoModel51...), each with its actions (animation /
           state names) and the assets they trigger (with frame windows), and every asset's parameters
           - effect name, bone, scale, colour... Layout from dt-12345's open-source xlink2 tool.
  gsys.bgapkginfo / .bgapkglist / .bgmsconf / .bptclconf (Shader\Project...sarc): the shader
           package's name and file list, the renderer setups ("setups": which features Default, Map,
           Layout, Closet, Island... switch on - shadows, SSAO, DOF, HDR, the NDSR upscaler...) and
           the particle system's buffer sizes. Many renderer settings are still unnamed (see T.6).
  .raw     Lib\agl\...\arrow.raw: not a mesh but a 32x32 RGBA picture - the mouse pointer. The JSON
           draws it as text; press "Textures" to see it and save it as PNG.
  .rsizetable  System\Resource\ResourceSizeTable: the memory the game reserves for every file (133,504
           entries). Files are stored as path hashes; at the end of a scan the tool names every hash it can
           match against the files it scanned, then lists sizes by folder, the 100 largest and all of them.
  .listing not a game file: the Switch 2 dumping tool's FTP server writes one per folder ('ls -l' list
           of that folder). Shown as "Folder listing (made by the FTP dumping tool…)".
  Mario Kart World terrain (TerrainArc\Game03_Proc\*.hght / .norm / .mate / *.extm): select one and click
  Textures to see it as a picture (heights, slopes, ground materials, far colour map, baked light,
  water, off-road slow-down); right-click a .hght file > "Open 3D view of this terrain tile" for the
  landscape in 3D, coloured by its ground materials. 6000000000 = the whole island.
  Lib\sead\nvn2_font\nvn2_font.xtx: Textures shows the debug font.

  Mario Kart World (first pass - headers and lists; deeper data still being worked out):
  .tscb    TerrainArc\<scene>.tscb: the terrain layout - 14 layers (height, normal, material, water,
           road, dirt, biome, baked light...) and every terrain square with its position and size.
  .hght/.norm/.mate/.extm  TerrainArc\<scene>\: one terrain square's layer ("TARB"): unpacked and
           its header shown; the pixel layout inside isn't decoded yet.
  .dlpl/.dlpg/.dlpa/.dlpr/.dalp/.bkls/.dcgm  Env\: baked lighting (light probes and light sources):
           counts, bounds and positions where known.
  .bcul/.bbox/.bgrd  Cull\: what can be seen from where - ID lists, every object's box, on/off grids
           (drawn as # and .).
  .dapg    Sound\Acoustic\Probe: sound reflection grid (64 x 64 table + records).
  .ghost   StaffGhost\: the developers' time-trial ghosts - recording date shown; replay data packed.
  .ainb    AI\: AI / game-flow node graphs - counts and all names used.
  .xtx     Lib\sead\nvn2_font\nvn2_font.xtx: a plain NVN texture - the built-in debug font (128 x 128,
           8 x 16 characters), drawn in the JSON as # and . .
  .baatarc (newer, "ATRA") sound attenuation curves kept by name hash (names/curves not decoded yet).
  .pccg    Cull\Gridify: the object IDs a visibility grid covers (+ cell data, not decoded yet).
  .sharc   ("AAHS") older agl shader archive with the GLSL source text (Japanese comments shown properly).
  .bphsc   many Mario Kart World .bphsc files hold no collision at all: shown as "(empty - no collision)".
           *_Water.bphsc hold a water height grid instead (128 x 128 cells): the JSON draws it with '~'.
  .bfcpx   (Mario Kart World) several font lists in one file are shown as "variants".
           (Super Mario Bros. Wonder) a range whose start has the top bit set is a range LEFT OUT -
           AccountNameFont.bfcpx takes U+0001-FFFF except U+0409 U+040A U+20A7 U+20AF. Shown as
           "characters_left_out"; the font viewer leaves those characters to the next font. OUR reading
           of the layout (it is the only one where all four ranges make sense).
  (Ocarina of Time, Switch 2 Edition - all below are OUR readings unless said otherwise)
  .bphhf   Phive\ModelHeightField: water planes, bogs, quicksand as a grid of heights (no Havok part).
           Grid size, cell size, height range, and a map ('.' = no surface, 0-9 = low-high). Bytes after
           the grid are not decoded.
  .bpheb   Phive\ElasticBody: spider webs as particles joined by springs - counts, bounds, the first
           200 of each. Some per-particle values and the last block are not decoded.
  .flnt    (.396: a version-4 file with plant names, like GerudoFortress_Adult.LowTree, is read as placement)
  .flnt    Foliage\ImpostorInfo: the branch/plant resources a tree is made from (names from the file),
           each with a range of 80-byte entries shown as numbers (meaning unknown).
           (.385) Two more layouts share the extension: Foliage\Placement\Scene\*.flnt - where small plants
           stand (resource name, positions, two directions; 11 bytes per plant at the end not decoded) - and
           Foliage\NodeTreeShootBranch\*.flnt - 12-byte records shown as they are (not understood).
           (.386) Placement files of version 2 (several resources, e.g. LowTree) read too.
           (.387) ...and version 8 (e.g. InsideGanonCastle.Ornament: 8 resources). Version 4 (Moss, Turf,
           Undergrowth) is plants on a grid of cells: per cell a key (x/y/z-like grid bytes) and how many
           plants, then 12 bytes per plant (sometimes one more number per cell). The layout accounts for
           every byte; what a plant's 12 bytes mean isn't worked out - shown as they are.
  .wbr     Effect\Blur: weapon swing trails - attack animation name, the frames the trail shows,
           frame count, and frame 0's 12 numbers (probably points along the blade - not checked).
  .buil/.buif ("BFFH") Switch 2 UI resources: the type name (e.g. Nintendo.Ui.ResModels.LayoutResData),
           sections and the pane/part names in its string pool. The layout data itself is not decoded.
  .bfres.mc ("MCPK") models packed with Nintendo's MeshCodec - NOT unpacked by ns2dig. The JSON links
           dt-12345's MeshCodec (https://github.com/dt-12345/MeshCodec, GPL-2.0) for anyone who wants to.
  Not decoded yet: .bklight ("BKLT" baked lights), .bpvsts / .bphnm ("Phive" volume stats / nav mesh),
           Movie\Ndve\*.dat ("NDVE"), Env\*.skybin (looks like 16-bit float sky tables - a guess).
  (Unreal Engine games, e.g. Yoshi and the Mysterious Book - layouts from Epic's published engine source)
  .pak     Unreal file archive: the JSON lists every file (size, compressed size, method). Files stored
           uncompressed are opened below it like a folder (pictures, text, .bnvib, .locres...). Files
           compressed with Oodle are only listed - ns2dig has no Oodle decompressor.
  .utoc    Unreal IoStore table of contents: chunk counts by type, compression, and (when indexed) every
           file name by folder with its size - e.g. 84,393 .uasset/.umap/.ubulk files in Yoshi's
           PJ045-Sage.utoc. The packages themselves (Zen package format) are not decoded.
  .ucas    Unreal IoStore data: unnamed chunks; what is inside is in the .utoc of the same name. For the
           global container (global.ucas) the JSON lists the script objects: every native C++ class,
           struct, enum and function of the engine and the game, by package (/Script/pj045 = the game).
           Big .ucas files (many GB) are no longer read into memory from a .nup.
  Oodle    ns2dig contains no Oodle code (the open-source decoders are GPL, ns2dig is MIT). If you put
           Unreal Engine's own oo2core_9_win64.dll (or another oo2core_*_win64.dll) next to ns2dig.py,
           ns2dig loads it and also opens the Oodle-compressed files in .pak archives. That DLL is
           Epic's/RAD's - it comes with Unreal Engine and with some PC games; ns2dig doesn't ship it.
           (Tested on Yoshi's PJ045-Sage.pak with a stand-in decoder, not with Epic's DLL itself.)
  .ttf/.otf/.ufont  plain fonts (Unreal's .ufont is an ordinary font file): names, glyphs, characters.
  AssetRegistry.bin  Unreal's asset index - identified by name, not decoded yet.

  VZIP     (Star Fox data.zip) OUR reading, from the first and last 16 MB of a 15.6 GB file: an index of
           files at the start (147,657 of them), then an ordinary ZIP64 with the data. Names are only 16-digit
           hashes, so files are shown by those plus what each turns out to be. LZ4 data (64 KB pieces) is
           unpacked - by the lz4 package if installed (py -3 -m pip install lz4, much faster), else by a
           built-in decoder. Both indexes place the data as if the file were 1,230,089,718 bytes shorter;
           ns2dig finds where that extra block sits by checking the zip's own entry headers and reads past
           it. What the block holds is not known.
           (.385) REAL NAMES: each file's name is the FNV-1a 64-bit hash of its lower-case path, e.g.
           b7b1c4ad86658343 = data/eclipse/audio/eclipse/generatedsoundbanks/switch2/init.bnk. A first pass
           over the small files collects every 'data/...' path written in them (VIPR records, text) and
           names the files whose hash matches; the rest keep their hash. OUR finding.
           (.386) Every file is searched now, of every VZIP archive of the game (base and update name each
           other's files), and any 'folder/name.ext' path counts, also without 'data/' in front. Slower
           (each archive is read twice), but more files get their names.
           (.388) The archive writes a file's hex name without leading zeros (096436c485b1170b shows as
           96436c485b1170b); before .388 those files - about 1 in 16 - never got their path back.
           (.390) More names: the game's program files (exefs\main etc.) are searched for paths too, and
           the endings the game uses are learned from the files already named (e.g. 'x.png' + '.0.
           nvn_gen2.raw') and tried on every other path of the same kind - an ending seen on more than one
           kind is tried on every path. Up to 3 rounds, as new names give new paths. Much faster with
           numpy installed (py -3 -m pip install numpy). The end of the console log lists what the files
           still without a name are, by type. OUR method.
           (.391) A file with no name whose contents are exactly those of a named file gets 'same_as' in its
           JSON (many asset records are stored twice, the second time under a hash we can't name).
           (.392) Wwise sound files with no name get 'wwise_source_id' and 'in_banks' in their JSON: each
           bank keeps, next to a sound's source id, the first 4 bytes of that sound file's 16-byte 'hash'
           block (checked on 1777 of 1780 embedded sounds), so the scan ties every sound file to the
           bank(s) that play it. Their real file names still aren't known. OUR finding.
           (.392) Events: each sound file also gets 'played_by_events', and each bank's JSON 'events' - the
           Wwise events that play it, found by following events -> actions -> containers -> sounds in the
           banks. Wwise numbers events with an FNV-1 32-bit hash of the lower-case name (checked: every bank's
           id is the hash of its file name), so every word in the program files and the game's text files
           is tried as a name (also with 'play_' in front); events with no name found show as #id.
           (.393) Full streamed sounds: many bank sounds are only the first moment of a sound streamed from its
           own .wem. The scan writes _wwise_streams.tsv (in its output folder) listing every sound file stored
           on its own by its link, and the sound player uses it to play a bank's sound in full ('Full sound
           read from its own file: ...' under the sound's details). Needs a scan with .393 or later.
           (.393) Unnamed banks are named from their Wwise ids: a bank's id is the Wwise id of its name and
           its language id that of its language, so <bank folder>/[<language>/]<name>.bnk is built from the
           words found and checked against the file's hash.
           (.394) Star Fox's language folders are named like english(us), german(de), spanish(es),
           spanish(419) (a language plus a 2-3 letter code or a 3-digit region number); these are worked
           out from each bank's language id, so the other languages' vo.bnk get their paths.
  VIPR     (Star Fox) asset records: the source paths an asset was built from, and the name each path has
           in data.zip. The 'GARD' blocks inside aren't decoded.
           (.388) A texture record also lists its versions ('texture_versions': format code, width, height,
           mip levels). Codes 0x91 and 0x92 are BC7, 0x83 is BC1 and 0x84 BC1 for colour maps (OUR reading, from decoded files). (.391) 0x9D / 0x9E come as a
           third 512x512 version of nearly every texture, sized 16 bytes per 4x4 block (BC3/5/7 or ASTC 4x4
           class) - no files of them were found in the archives, so they can't be checked; 0x9d / 0x9e and
           others aren't known yet.
  Switch 2 texture data? (no name)  (.390, Star Fox) a file whose name wasn't found but whose size is exactly
           a whole BC1 or BC7 texture (every mip level). The JSON lists the sizes that fit. The ones we
           decoded were clean textures, probably the extra smaller copies the .import records list. They
           don't open in the viewer: without the record the size and format would be a guess. OUR reading.
  _unrecognised_files.txt  (.389) written in the scan's output folder when some files have no recognised
           header: every such file, with its size and first 16 bytes (the console lists one example per extension).
  (.391) Mesh buffers OPEN in the 3D view (right click the JSON: Open 3D view of this mesh), read straight
           from data.zip. Shown in their -1..1 box: the real size isn't in the file.
  Mesh buffer (no header)  (.389, Star Fox) files with no header that hold one model's mesh: a list of
           triangle corners (u16), then the vertex data, each attribute as its own block. Recognised only when
           the corners are in first-use order and the rest divides exactly by the vertex count. Positions are
           signed 16-bit numbers from -1 to 1, scaled to the model's box (the vertex data starts on a 4-byte
           boundary, so 2 filler bytes follow an odd number of corners); the real size and what the other
           blocks hold must be in a file not found yet. OUR reading.
  nvn_gen2.raw  (.388, Star Fox) <source>.<n>.nvn_gen2.raw: built Switch 2 texture data with no header.
           Its size and format come from <source>.import; ns2dig matches the file's size against the
           versions listed there ('.0' usually holds every mip level, '.1' only the small ones). The data
           is in Switch 2 GPU order: 64-byte x 8-row blocks like Switch 1, but the 16-byte pieces inside
           a block go in a different order (worked out from the Nintendo logo, OUR reading). BC7 and BC1 ones
           OPEN in the texture viewer (View textures), straight from inside data.zip, also from a .nup;
           the record is looked for in the update's data.zip and the base one. Other formats show
           their record in the JSON but don't open yet.
  BKHD     Wwise sound banks (.bnk, Audiokinetic's sound engine): version, bank id, platform, sections,
           objects by type (names from community notes), embedded sounds.
  (.395, Ocarina of Time)
  .bphnm   Phive navigation mesh: Havok AI's hkaiNavMesh (the walkable floor used for path finding) and its
           cluster graph, read through the file's own Havok type descriptions. The JSON gives the counts,
           bounds and links to neighbouring pieces; the 3D view draws the floor (right click the JSON:
           Open 3D view of this nav mesh).
           (.396) Ocarina of Time compresses its files with zstd dictionaries (romfs\Pack\ZsDic.pack.zs);
           the 3D view now loads them (from the update's romfs, else the base game's), so its collision
           shapes and nav meshes open. Empty template nav meshes (TemplateSingle) are named as such.
  BKLT     .bklight baked lights: point lights (28 bytes: position, colour, one value), spot lights (52
           bytes: position, direction, colour, cone angle and three values) and a third kind (60 bytes:
           position, two directions, six values - perhaps area lights). OUR reading, accounts for every byte.
  NDVE     Movie/Ndve/*.dat: a header and two sections (the first tagged NDSR, the second with a table) -
           described, purpose not known. OUR reading.
  .bpvsts  Phive volume stats: the grid header (corner, block counts); the packed body isn't decoded.
  .skybin  Headerless sky data in 4 KB GPU-style pages - described, not decoded.

  (.401, Pokémon Legends Z-A, Switch 2 Edition - Game Freak's Trinity engine. All OUR readings, checked
   against the game's own files; the head and tail of the 3.3 GB data.trpfs and the other files sent)
  data.trpfs  The game's pack file ("ONEPACK"): about 9,900 packs (.trpak, FlatBuffers) holding nearly all its
           178,109 files, each Oodle-compressed (type 3) or stored (255). OPENED AS A FOLDER. Like .pak files it
           needs Oodle: put oo2core_9_win64.dll (from Unreal Engine or a PC game) next to ns2dig.py and
           ns2dig.exe - without it only the pack list is shown. Files are known only by a 64-bit hash of their
           path (FNV-1a with Trinity's own starting value, 0xCBF29CE484222645 - every pack name in data.trpfd
           matches it). Names are found three ways:
             - paths written inside the game's files and program (e.g. field/model/t1/t1_ev/...);
             - pack names: each is the path of its main file with the slashes taken out
               ('ik_effectdatabattleebeb006eb006_ballout.ptcl' = ik_effect/data/battle/eb/eb006/eb006_ballout.ptcl).
               ns2dig puts the slashes back by trying splits - at folder names already found, at a word repeated
               right after itself, and where pack names that start the same go different ways - until the hash
               matches a file. This names about 7,700 of the 9,892 packs (about 2 minutes - once per
               scan). (.402) Only certain folder names are used to start from (folders of files already named),
               which took it from 893 packs in .401 to about 7,700;
             - file names written inside a pack's files (pm0770_11_00.trmtr, a texture's own name) tried in the
               folders of that pack's files already named, and the folders above them.
           Named files appear at their paths; the rest under _unnamed\<pack>\<hash>. On the head of the
           file sent, 1,026 of 1,113 files got their path. Files inside open in the viewers that read their
           type (textures, sounds), read straight from data.trpfs (only that pack is read). (.402) Also when
           the game is a .nup (data.trpfd is stored compressed there, and wasn't read before).
  data.trpfd  Its table of contents: every file's path hash, which pack holds it, each pack's name, size and file
           count.
  data.trfmd(.bkup)  For every file (by the same hash) a Unix time - OUR reading: when it was built (May 2023 to
           June 2025 in the copy sent).
  .trowc   Engine config: the names of the memory heaps (appHeap, gfx2, vfx2, physics, ui2d, fs, lua, sound,
           eventSystem, object) then binary settings, not decoded.
  Trinity .tr* files (trmdl, trmsh, trmbf, trmtr, trskl, tranm, traef, trcol, trscn, trtml...) are FlatBuffers
           with no header tag: known by their extension, the words they hold listed. Several meanings are OUR
           guesses from the name - "File types" says which. Not decoded further yet.
           (.403) FlatBuffers are now also read WITHOUT their schema: the JSON's "structure" shows each table's
           fields by number (f0, f1...), each value guessed from its shape - text, a list of texts, a list of tables
           (first three shown), a table, a number. Field meanings aren't known; it is OUR structural reading. Files
           with no name found that are FlatBuffers (most of them) say so, with their words and structure, instead
           of "unknown". New types: .trspn, .trmae, .truno, .trbsm, .trslt, .trpmcatalog (Pokémon resource table).
           Other .bin files inside data.trpfs that are FlatBuffers (world\exl\shop\...) too.
           (.403) Naming: paths written relative to some folder of the game rather than the file's own (the
           resource table's pm0000/pm0000_00_00/pm0000_00_00.trmdl = ik_pokemon/data/pm0000/...) are tried below
           every folder already known to hold that first name.
  TRTX     (.403) Trinity textures: a short header (TRTX0010, TRTD) then an ordinary DDS file. The JSON gives
           size and format (e.g. BC7 sRGB 64x64); they OPEN in the texture viewer (Textures). Loose .dds files
           open too (BC1/3/4/5/6H/7, RGBA8, BGRA8).
  .hkx     (.404) Plain Havok 2022 tagfiles (Pokémon's *_defence.hkx): read through their own Havok type
           descriptions - objects by class (hknpCapsuleShape, hknpRagdollData, hkaSkeleton...) and the full
           data. That they are the shapes attacks hit is OUR guess from the name.
  Game Freak text (.404) {a|b} shows a choice of wording by the player's gender or a number (masculine|feminine,
           one|many - OUR reading), [icon: name] an icon in the line. Text files without a name are recognised
           by their exact layout. ik_message\grammar\*.dat of 2 bytes are empty grammar tables (count 0).
  ik_message\grammar\<language>.dat  (.405) The articles put before names: each word form (the game's own
           names from grammar_wordform.h: DEFART, INDART, DEFARTCAP, German NOM/ACC, French A_/DE_...) for each
           class of word (e.g. English "a " / "an "; German der/die/das). Which class is which is OUR guess.
  Game Freak text (.405) Lines Game Freak marks as empty (code BDFF holding the line's own number) show as
           [no text]; a file of only those says it has no text in that language.
  .trcol   (.405) Collision meshes: Havok tagfiles written with 4-byte fields (arrays are ITEM-table indexes,
           not relative offsets; hkReferencedObject's member count carries a flag, 0x20000 = none). Read fully: the
           hknpMeshShape is decoded to triangles - the JSON's "mesh" gives vertex / triangle / section counts and
           bounds (e.g. the south station: 1,393 triangles, 87 m wide).
           They OPEN IN THE 3D VIEW (right click > Open 3D view of this collision shape), read straight from
           data.trpfs; one colour per surface tag.
  (.406) Each sort set has three files: <list>_initial_to_sort.dat (letter ranges), <list>_initial_index.dat
           (each entry's letter group) and <list>_sort_table.dat (the entries in alphabetical order) - the other two
           are named from the first (their names checked against the game's hashes) and read.
  Models   (.411) Trinity models (.trmsh + .trmbf) OPEN IN THE 3D VIEW, read straight from data.trpfs:
           right click a .trmsh, .trmdl or .trmbf > Open 3D view of this mesh (a .trmdl / .trmbf opens the .trmsh of
           the same name - the full-detail model; the _lod1-3 files are the simpler ones). Parts are coloured by
           material name; (.412) textured: each material's colour baked from its .trmtr (the mesh's name without
           _lodN) - BaseColor blended towards BaseColorLayer1-4 by the layer mask (_lym: R G B A), times the
           albedo (_alb), in linear light; see-through where the albedo is (plants' leaf cards). OUR reading of
           the shader's idea: lighting, normal maps, specular, rim and shadow colours are left out. (.413) The
           texture coordinates' v counts from the bottom (in .412 textures were upside down: tulip cards hung
           down). (.414) Each material's UVScaleOffset and its samplers' wrap modes are applied: many Pokemon
           textures hold only half the body (u scale 2) and the other half is mirrored (in .413 one leg or
           arm had the wrong colours: Mega Medicham's legs, Charmander's belly). OUR reading of the wrap
           codes: 6 = mirror, 7 = clamp, others repeat. (.415) Models are lit (light and shade from the
           vertex normals; .412-.414 drew them flat by mistake), and ambient occlusion is baked in where the
           material's shader has EnableAOMap = True (OcclusionMap's red channel x OcclusionStrength - OUR
           reading). Normal maps aren't applied yet. Plants' vertex colours are not colours: black at the
           root, white at the top, with EnableVertexBaseColor = False and WindReceiverType = Simple - OUR
           reading: how much the wind sways each vertex, so they are left out. (.415) Skeleton and
           animations: a model with a .trskl beside it (its name without _lodN) gets its bones, and the
           animation list holds the .tranm files in the model's folder of the scan; pick one, then Play or the
           frame slider. OUR reading of the .trskl: bones [name, transform (scale, rotation as Euler x y z
           radians with R = Rz Ry Rx, translation), parent, joint number], joints [inverse bind matrix]; each
           vertex follows up to 4 joints (attribute 7, u8) by weights (attribute 8, unorm16). Checked: every
           bone's world matrix x its joint's inverse bind matrix = identity to 2e-7 (Mega Medicham, Pikachu).
           OUR reading of the .tranm: {loop, frames, frames per second}, tracks [bone name, scale, rotation,
           translation], each one value, a value per frame, or keys at frames (u16 or u8); rotations 3 x u16
           packed quaternions (2 bits: the left-out largest component, always positive; three 15-bit values
           x (pi/2)/32767 - pi/4). Checked: bones with one-value tracks match the skeleton's rotation to 0.005
           degrees. Straight-line steps between keys (OUR choice). "Keep in place" takes out the walk's
           forward movement (the "waist" bone's, across the ground only). Not yet: the .tracm, .traef and
           .trcrv files beside the animations (material / effect / curve tracks - eye blinks etc.). (.416) Small models
           (under about 0.4 m across, e.g. Pikachu) start framed, not 100 m away.
           (.417) Surface detail: each material's normal map (NormalMap at UVScaleOffsetNormal, with its
           sampler's wrap) is baked into the mesh's texture space like the colours and drawn with a small
           shader: the same light per pixel, the normal bent by the map (OUR reading: x along u, y along the
           texture's up, as the eye's dome shows; turned round on mirrored halves). Needs OpenGL 2 shaders;
           without them models are drawn as before. Eyes get their shine (HighlightMaskMap x
           EmissionColorLayer5 at UVScaleOffset1). An animation's .tracm is read for UVScaleOffset1 - the eye
           shine slides while the eyelids shut (eye01) - and the eye is re-baked as it moves; its shown /
           hidden tracks are all "shown" in our samples and aren't used. Its .traef events (e.g. a voice
           sound at frames 17-18) are listed in the info box, not played. .trcrv: a few keyed values with
           no names - not used. (2027-01-01.418) Each .tracm's show / hide tracks are read into its
           JSON, and the scan writes _tracm_show_hide.txt: every .tracm whose tracks aren't all "always
           shown", with the mesh shapes that differ (all 17 of Pikachu's we've seen show every shape). (2027-01-01.419) The 3D view plays them:
           each mesh shape is shown or hidden as the animation's .tracm says (OUR reading: type 1 one value;
           2 a bit per frame; 3 / 4 frame numbers, u16 / u8, with a bit each - checked on all 80938 .tracm
           of the scan's list, and on Slowbro's sleep and blink). With no animation picked, parts show as the
           model's wait animation starts, so spare eyes and eyelids stay hidden. A material used by two mesh
           shapes gets a list entry for each ("body_a [body]"). (.420) The scan reads every .traef's events into
           its JSON and writes _traef_events.txt (each kind of event, how often, and its settings' values), and
           _wwise_event_sounds.txt (each Wwise event and the sounds its banks lead to) - the ground work for
           playing animation sounds and effects. (.421) The 3D view plays a clip's sounds at their frames
           (Audio/PostEvent, PokeVoiceEvent, PostLoopEvent; "Play the animation's sounds" turns them off), and
           the info box says which sound each event plays. _wwise_event_sounds.txt is now built from every bank's
           events, play actions, containers and sounds (OUR reading of the banks: a switch container's switch
           groups - e.g. the voice's VoiceType ATK / EX1 / SAD - are matched to the event's own settings, else
           its default; where several sounds fit, as with a random container, one is picked at random). Not
           copied from the game: Probability and Priority aren't applied, a loop sound plays once, the sound
           isn't placed at its bone, and effects (Particle/...) are only listed - ns2dig can't draw the game's
           particles. (.420's list was empty: the banks beside Stream.pck weren't found inside a NUP archive.)
           (.422) Scenes: a .trscn opens in the 3D view with every model it places, where it places it -
           objects (position, rotation, scale; children relative to their parent), object templates, models, and
           instance lists (.trins: a model's places as 4 x 4 matrices) - and its sub-scenes. Each model is read
           once; textures are small (256). The scan names scenes that had no name from their own name
           (<folder>/<name>_/<name>_0.trscn, kept only when the hash matches - all 431 of Lumiose City's pack in
           OUR test), and the scene JSON lists what it places ("scene"). Not yet: the game's list of which scenes
           make up a whole area (a city block, a district's small objects and its trees are separate scenes).
           (.423) Materials with the "Shadow" shader (shapes only for casting shadows: three crossed cards in
           each tree, a box over each building) aren't drawn - in a single model they start unticked. Where a
           material says EnableVertexBaseColor, its colour texture is multiplied by the vertex colours (Lumiose's
           roofs and walls: green, blue, red, orange - they were white). OUR reading; vertex colours used as
           they are stored (not converted from linear), VertexColorIntensity not applied.
           (.424) A whole area at once: opening Lumiose City's own root scene
           (world/ik_scene/field/area/t1/sub_scene/field_/field_0.trscn) shows the whole city - every block
           (t1_bk01 - t1_bk25), their buildings, and the small / medium / large object and light scenes of every
           district. Versions the game swaps in for a story step or quest (scene files named "_replace...") are
           left out, as they'd stand on top of the normal ones - OUR choice; the info box lists them and each still
           opens on its own. Models are placed biggest first, so if the vertex limit (24 million) is reached it's
           small, many-times-placed objects that are left out (the info box counts them). With over 1,500
           material textures, each is 128 pixels.
           (.425) Where a place has only "_replace" versions (no plain scene beside them) the first version by name
           is drawn, so it isn't an empty hole: the dungeon entrance west of the centre (t1_g02_1_dungeon_entrance
           _replace01) and the Prism Tower's place (t1_replace_000_sub1: the tower's far model in its first
           scaffolding - sub1 to sub7 are the tower through the story). Versions beside a plain scene are still left
           out; versions without a number (..._replace_allchrcol, ..._replace_yukarizone) too. The info box lists
           both, and sub-scenes the field lists that aren't in the game's files. OUR choice, from the names - the
           game picks by story progress, which ns2dig doesn't read. The sky dome and the far landscape
           (field/model/env/sky, enkei: ~9 km across) start unticked and the view fits the city.
           (.426) The "_replace" story versions turned out to add pieces rather than stand instead of the plain
           scene: Lumiose's t1_bk14 has no ground under the Jaune square (its t1_bk14_replace01 adds it - the market
           square), t1_bk03 none under Wild Zone 1's park (t1_bk03_replace01). So of each numbered set the first
           (replace01, the state from early in the game) is now drawn, beside the plain scene, and the later ones
           left out; the same model at the same place listed again is drawn once (the info box counts them). OUR
           reading - the game picks by story progress. The sky and far landscape now really start unticked (in
           .425 they were only out of sight).
           (.427) Lumiose's special buildings - the tenant building, the gate building, Quasar, the TV building, the
           Pokémon Centre's inside, the south station's platform and canopy, parts of the Prism Tower - use a building
           shader (BuildingTilingColorAdjust) with no BaseColorMap, so they were plain white: their colour is now
           BaseColorMap1 (a grey image) taken between the material's LowColor and HiColor. OUR reading; the shader's
           tiling detail (a second texture on the second UV set) is left out. (.428) Where there's no BaseColorMap1
           either (the south station's platform, its edge and its glass canopy) the grey is the PackedMap's red
           (…_grm: grey, roughness, metal - OUR reading of the name). Ground decals (Decal shader - the
           stain at every street lamp's foot, some benches) are see-through in the game; ns2dig would draw them as
           solid white boxes, so they're left out (counted in the info box; a single model view has them unticked).
           Vertex colours stored as 4 x float32 (vertex format 54 - half of Lumiose's blocks: t1_b02, b03, b07, b08,
           b11, b12, b13, b16, b17, b21) are read too: their roofs were left uncoloured (the red roofs of the
           west and north). The .trmsh JSON names the format.
           The scan names scenes whose folder is only known from a scene read later (Lumiose's t1_streaming_xl):
           they're tried again after the last pack.
           The .trmsh JSON's "mesh" lists each
           shape's parts (material, triangles) and vertex layout. OUR reading: positions 3 x float32 (or 4 x float16),
           indices 8/16/32-bit by the shape's polygon type.
  Naming   (.409) The pack-name step tries 4x more splits per pack: with many folder names known, the old
           limit ran out before the right split (OUR test on the base game: 7,636 -> 7,805 packs).
           (.408) Each data.trpfs gets _trinity_names_<its path>.txt in the output folder: every named file's
           hash and path, so two scans can be compared.
  Compiled Lua (.406) Lua 5.4 bytecode (\x1bLua, .blua): its source file name and the words in it are listed;
           not decompiled.
  Fonts    (.406) Nintendo obfuscated fonts without a name (inside a .bfcpx's pack) are recognised by their header.
  Naming   (.406) A second pass for the packs whose names couldn't be turned back into paths, with folder names
           from all paths written in the game's files and program (kept only where they appear in those pack names).
  ik_message\sort\<language>\*.dat  (.403) Sort tables (.405: also recognised without a name, by layout): pairs of positions - OUR reading: for each first letter,
           where its entries sit in the game's sorted list (moves etc.).
  .dat (ik_message\dat\<language>\)  The game's text, in Game Freak's format: UTF-16 lines, each scrambled with a
           key that changes every character - unscrambled. [VAR type(args)] marks a value filled in when shown.
           (.402) A file whose lines are all ダミー ('dummy') is a placeholder - the JSON says so.
  .tbl (AHTB)  Label tables: the names of the lines of the .dat of the same name (hash + label).
  VFXB     (.ptcl) Nintendo's particle effects: version and the names inside listed; not decoded.
  .pck     Wwise file package (AKPK): its banks and sounds by Wwise id and language - OPENED AS A FOLDER
           (<language>\<id>.wem, banks by their name where a word of the game's files matches their id).
           The big Stream.pck files (841 MB) are read entry by entry, not into memory. Each sound gets the banks
           and events that use it: in this Wwise version (bank version 145) a sound's id in the package is its
           Wwise source id. Sounds PLAY in the sound player, read straight from the package.
  .bnk     (.401) Standalone banks (bank version 145) are read too, with their events - named where a word of
           the game's files has the event's Wwise id.

  RIFF     Wwise audio (.wem): codec (e.g. PTADPCM, Vorbis, Opus - names per vgmstream), channels, rate,
           length where the codec allows.
           (.385) PLAYS in the sound player (Play sound), straight from inside data.zip - only that file is
           read and unpacked, also from a .nup. PTADPCM (Star Fox's codec), 16-bit PCM and (.386) Wwise
           "Opus WEM" (fmt 0x3041: raw Opus packets, sizes in the 'seek' chunk - layout per vgmstream,
           decoded with libopus) and (.392) Wwise Vorbis (fmt 0xFFFF, Wwise 2012+ layout: rebuilt into standard Ogg
           Vorbis, decoded with stb_vorbis) play; Wwise Ogg Opus doesn't yet. The PTADPCM decoder and its table come from vgmstream (ISC licence; its
           copyright notice is in snd_core.h). Sound banks with sounds inside (DIDX/DATA) list and play them;
           banks without (like init.bnk) say so.

SENDING A SAMPLE OF A HUGE FILE
  (.387) In ns2dig: right-click a file or folder > ROM > "Create ZIP of sample...", or the "Bulk sample
  ZIP" button (paste paths, one per line). Each file goes in the ZIP as a sample: up to 32 MB the whole
  file; bigger ones their first and last 16 MB (<name>_head.bin, <name>_tail.bin) and <name>_size.txt;
  a file inside a VZIP archive (Star Fox data.zip) just that file, unpacked (a folder there: every file
  below it). Nothing is unpacked to disk first. The same as sample_cut.py, without running Python:
  sample_cut.py (next to ns2dig.py) cuts the first and last 16 MB of a file - also one inside a .nup -
  so a format can be looked at without sending GBs:
    py -3 sample_cut.py "X:\path\Game.nup" base/romfs/data.zip
  It writes <name>_head.bin and <name>_tail.bin in the current folder and prints the full size.
  .locres  Unreal localised text (namespace -> key -> text); .locmeta: the original and translated languages.
  .res .brk .dict .icu ...  ICU library data (locale names, line breaking) that Unreal brings along.
  .mp4     Standard MP4 video: duration, picture size, frame rate, codecs. Only the header box is read.
           (.385) Plays in the video player (Play video): decoded by Windows' own Media Foundation, so
           H.264 / AAC need nothing extra (H.265 needs Microsoft's HEVC extension). Sound plays at 1x speed.
           On Windows "N" editions install the Media Feature Pack.
  TessellationTable.bin  Unreal Engine renderer data (identified by name; not decoded).
  A file inside an archive that a reader fails on is now reported on its own; before .384 it made the
           whole archive (e.g. an actor .pack.zs) be skipped.
  .bushvt  UI layout shader variation tables;
  .webm    videos (romfs\Movie: move guides, skill demos...; VP9, 960x540, 60 frames a second, no
           sound). Click one and press "Play" (or double-click it): the video player plays it in a
           loop. Space = play/pause, Left/Right arrows (or the arrow buttons) = one frame back or on,
           the slider jumps anywhere, speed 0.1x to 2x, "Save frame as PNG..." saves the frame shown.
           Decoded with libvpx (BSD licence, source\vpx\LICENSE_libvpx), so no Windows video add-ons
           are needed.
  .bfres   3D models and animations (Model\*.bfres.zs, about 5,800 files). JSON: for a model, its
           parts (shapes) with vertex/triangle counts and vertex formats, materials with the
           textures each uses (albedo, normal map, roughness...), the skeleton (bone tree with
           positions) and the list of textures needed; for an X.anim.bfres file, its skeletal,
           material and visibility animations with frame counts.
           Click a model file and press "3D view" (or double-click it) to see the model in its
           bind pose with its colour textures (read from romfs\Tex\<name>.bntx.zs - the newest
           update's copy, else the base game's); the "Textures" box switches them off. Parts
           the game keeps hidden until needed (alternative eyelids, mouths...) start unticked;
           untick/tick parts to hide/show them. The parts list has three
           columns: # (the part's number in the model, in file order; attached heads/ties are
           numbered after the body), the part name (shape__material; "Head: " / "Tie03: "
           for attached models) and its triangle count. Click a column header to sort by it
           (click again to reverse), or pick an order in the box above the list (name A-Z -
           the order it starts in - biggest first, number, by model, shown first); type in "Find a part..." to
           narrow the list - Show all / Hide all then apply to just the parts listed. Exports like the terrain (OBJ/PLY/STL/GLB);
           GLB and OBJ exports include the colour textures (inside the GLB, or as PNG files
           next to the OBJ).
           Animations: the 3D view looks for animation files for the model - its own
           X.anim.bfres.zs, and shared ones the game uses under another name: DK's body
           (DonkeyKong, DonkeyKongNaked) uses PlayerAnimation (768 moves), his head
           PlayerHeadAnimation, his ties PlayerTieAnimation; Pauline outfits use
           PaulineAnimation... MKW drivers (Driver_X) find DriverA_X_Common (character
           select, waiting, race intro) and DriverA_X_Kart / _SBike / _MBike / _LBike (driving,
           drifts, tricks, items, finishing); outfits use their own vehicle files and the base
           character's Common, and outfits without files (MarioCasual...) use the base
           character's (KoopaJrRiders -> KoopaJr). Driver_X.anim itself only has eye clips.
           MKW drivers' faces: the model has a hidden face rig (its Vp_Motion_... user data: about
           40 face bones under Head - eyelids, eyebrows, lips, cheeks...) and the game poses it
           from a table texture, Tex\CmnTex_Motion_Driver_X_FullyConnected_Mot (one row per face
           pose, one column per face bone). The "Face" list under the animations picks a pose;
           they come in sets of 3, and each is named by measuring its eyelids (open / half closed
           / closed, per eye when they differ). Pose 0 is used at first.
           "As stored" shows the face as the model file has it (eyelids half down).
           Hair under the cap (our fix, not from the game's files): drivers with a cap (Mario,
           Luigi...) have the top of their hair (bones Hair_Top / Hair_Frizz) in the hair mesh, and
           it pokes out through the cap; the game hides it in its code. Those hair triangles are
           a separate entry, "... (under the cap)", which starts hidden - tick it to see them.
           (newest update's copy first). Pick the file in the first list
           and an animation in the second; Play/Pause and the frame slider control it. The
           speed box next to Play: 1x is 60 frames a second (the game's speed); 0.25x, 0.5x
           and 2x (120) are there too. "Keep in place" (on by default) takes out the Root bone's travel,
           so cutscene moves that walk DK far across the scene stay in view.
           (These games store animation curves in a newer form - Hermite keys with a value and
           a slope each - which the viewer now reads.)
           "Other animation file..." loads any .anim.bfres.zs, e.g. a cutscene's
           Demo...PlayerAnimation for DK. Bones are matched by name. (Exports are always the
           bind pose.)
           DK in one piece: opening DonkeyKong (or DonkeyKongNaked, or a Bananza form such as
           KongStyle) also loads his head and attaches it to the body's NeckPoint bone, and for
           DonkeyKong all his ties on TiePoint (Tie00 shown; tick another "TieNN" part in the
           list to swap). The head and tie play the animation of the same name from their own
           files (PlayerHeadAnimation, PlayerTieAnimation) so the face and tie move with the
           body (PlayerTieAnimation only has cutscene and special clips - in normal play the
           tie is swung by cloth physics, which isn't simulated here). The "Head and tie
           attached" box hides or shows them.
           Other characters in one piece: for any other model, the viewer reads the actor's
           pack (Pack\Actor\<name>.pack.zs) the way the game does: its SubActorParam lists the
           models fixed to the body and which bone each goes on, and those models' own packs
           list theirs. Pauline: her head on NeckPoint, and her hair on the head's Head bone.
           Each joined model plays the clip of the same name from its own animation files
           (PaulineHairAnimation for her hair). Without a pack, a model called <name>Head is
           joined on NeckPoint as before.
           Colours: models whose animation files hold colour clips (DK: FurColor00-36,
           FurMaxColor, PantsColor00-09, PantsColorPattern00-09 in DonkeyKong(Animation).anim) get
           a "Colours" list under the animation controls (furs carry their in-game names, e.g.
           "FurColor32 - Fractone Gradient Fur", from Glossary\Cloth in the English messages). A still clip swaps the parts' colour
           texture and tint, and stays on while you pick more (fur from one, pants from another);
           an "(animated)" one (Damage..., FillAdrenaline...) plays its flash or glow on a loop,
           with or without a body animation. "Colours: as modelled" undoes them all. Exports use
           the swapped textures but not the tints. Gradient furs (FurColor18 and up): the clip's
           mask (DonkeyKongMask_Msk.N) is projected onto DK from the front and its pattern colour
           blended over the fur towards the hands, forearms, hips and the top of the head (Split
           furs: one side), per vertex - the game does it per pixel, so edges are softer here
           and colours approximate. Not drawn: the extra
           roughness / metal maps; glow is an even colour added over the part.
           Faces: DK's face moves by key shapes (morph targets: Joy, Angry, Chew, Shout... on the
           brow, mouth, tongue and teeth), driven by the shape clips in DonkeyKongHead.anim of
           the same name as the body clip - these play along with the body. Opening
           DonkeyKongHead on its own lists those face clips too.
           Eyes: material clips that move the eye texture (EyeCircle, EyeHighlight,
           MinecartTurnLeft... - the pupils look around) and visibility clips that swap the
           eyelid pieces (Rest - drowsy half-closed eyes, WaitEatHit...) also play, when the
           file has a clip of that name. The eyes' shine (the "EmmMix" texture) is added on top
           of the eye; EyeHighlight moves it. The animation list now includes every clip a file has
           (bones, face, eyes, visibility). Files with only colour clips (DonkeyKongAnimation,
           DonkeyKong.anim's trouser colours) are still skipped - those aren't shown yet.
           Cloth overlay while animating: particles, links and collision shapes follow the
           nearest bone of the skeleton, so they stay on the moving model (no swinging - that
           would need the cloth simulation). The neck band under the knot follows the tie
           that's ticked: its colour texture becomes DonkeyKongTie_Alb.<tie number> (as the
           game does); tie 09 uses the body's own Tie_09 band, and ties 10 and 11 bring their
           own neck piece so the band is hidden.
  (.bfres, .bars, .asb and .baev files up to 400 MB are read (.401: also .bfsha, .bnk, .trpfd, .trfmd and
  .bkup); other types up to 32 MB.)
  .msbp    message project (Mals\<language>.Product.*.sarc.zs\project.msbp): the named text colours
           (MainHintAccent, CharacterName, EmeraldAccent...). In .msbt JSON a colour tag is [0:3 NN-00]
           (colour NN from this list; [0:3 FF-FF] ends it). The event viewer draws coloured words in
           these colours (very bright ones darkened so they stay readable on the white page).
  .bfevfl  event scripts (Event\EventFlow, ~360 files): conversations, cutscenes, shops, credits.
           JSON: each flowchart's entry points (Talk, Wait...) with a readable "script" - the steps in
           order, e.g. "Event8: NpcCommon.TalkMessage(ActorName="NpcEel", MessageLabelSuffix=...)",
           "switch NpcCommon.TalkMessageSelect2(...)" with a "case" per answer, "at the same time:"
           for parallel branches, "go to EventN" where paths meet - then the actors (with the actions
           and questions each one offers) and every event in full. X_TL001 files are timelines: timed
           clips such as a cutscene's voice line (StartVoice LabelName=Talk_...).
           Event viewer: click a .bfevfl file and press "Event" (or double-click it). Left: the
           script's entry points (Talk, Wait...) and timelines. Right: the steps in order with the
           real dialogue under them, in the language picked at the top (read from romfs\Mals of
           the newest update): questions show each answer's text next to its branch, parallel
           steps are grouped, "continues at EventN" marks where paths meet. "Dialogue only" hides
           steps without text; "Show step settings" shows each step's parameters. Text can be
           selected and copied. Works without re-extracting.
           Version 4 files (Nintendo Switch Sports Resort) also have sub-flows that return a result
           ("return 1") and calls that branch on it ("run X and switch on its result" / "result 1:").
  Env\*.genvb.zs  lighting / environment archives, one per level, mini-game and menu. Inside, Nintendo AAMP
           parameter files (decoded to JSON; names are stored as hashes, about half are recovered -
           the rest show as 0x........):
             .bprojgfxbase  sun/moon/stars, fog, height fog, sky, clouds, wind, shadows, exposure
                            (default + one per area or cutscene, e.g. demodonkeydance002)
             .baglblm bloom  .bagldof depth of field  .baglccr colour correction  .baglsky sky
             .baglenv lights and fogs  .baglenvset presets  .baglshpp shadows  .bgenv file index
             .baglcube reflection cubemap capture points (name, position, near/far, on/off; the
                       JSON lists them under capture_points)
             .baglfila anti-aliasing (FXAA, in the *LevelMap archives; only some names known)
           Colours show as rgba plus #RRGGBB (bright HDR light colours: the hue, plus 'brightness').
           collect.genvres holds the level's environment textures: press "Textures" to view them.
           default.bgsdw (ProductCommon, Layout, ClosetScene...): which light casts the sun shadow,
           an optional projected shadow texture and the ambient occlusion (SSAO) settings - listed in
           the Lighting viewer as "Shadow light, projected shadow, SSAO".
           .baglvolm (ForestLevel maskon / maskoff): volumetric light - the sun shafts through the
           trees: each unit's distance range, layers, colour and shadow strength.
           default\default.bofx (some levels): the sun's lens flare - a BFRES with the flare textures and
           its settings (default.baglofx): which textures, and for each of up to 20 flare elements where
           along the light-to-screen line it sits, its size, colour and intensity. In the Lighting
           viewer it is listed as "Lens flare (sun)", with a "Lens flare textures" button.
           Lighting viewer: select a .genvb.zs archive folder in the tree (or any file in it) and press
           "Lighting" (or double-click a file). Left: the files, by kind (sun/fog/sky, lights, sky,
           bloom, depth of field, colour correction, shadows...). Right: a rough preview of the sky,
           sun position, ground and fog for the chosen setup (e.g. demodonkeydance002 uses its own
           files where it has them, otherwise the default ones), colour swatches for the main
           lights, and every setting of the chosen file with colour swatches. "Compare with" puts
           another file of the same kind alongside (a cutscene's file is compared with default
           automatically); differences are highlighted, "Only differences" hides the rest.
           Ctrl+C / right-click copies the selected rows. Reads the game files directly, so it
           works without re-extracting.
  .asb     animation state graphs (AS\*.root.asb.zs) and .baev animation events
           (AnimationEvent\AsNode\*.baev.zs): the node layout isn't decoded, but the JSON lists
           every animation, state and parameter name in the file (e.g. DonkeyKong.root has 1,365,
           such as Wait, RunStart, PunchChargeLeft, MinecartWait), so these names are searchable.
  .bphcl   cloth / hair / fur physics (Phive\Cloth, Havok Cloth 2022): for each simulated piece
           (e.g. DonkeyKongTie00 -> Cloth_Tie) its bones, particles (which are pinned to the
           animation), rest positions, mass, gravity and damping, the constraints holding it together
           with their stiffness, and the collision capsules / spheres / planes it can't pass through
           (DK's tie has a pair for each Bananza form). "settings" is the game's own cloth setup
           (AAMP: cloth name, base bone, preset such as SpringGravity0); "full_data" is everything.
           3D view: click a .bphcl and press "3D view" (or double-click it) - the model of the same name
           (e.g. DonkeyKongTie00) opens with its cloth drawn on it: particles as small diamonds
           (yellow = simulated, red = pinned to the animation), links as lines (cyan standard, green
           stretch, orange bend) and collision shapes as purple wireframes. Each is a part in the list
           (the Bananza forms' collision shapes start unticked); "Cloth physics" turns them all on/off.
           Models with a cloth file of their own name (DonkeyKongHead, BossKong...) show it too, and
           DK's attached head and tie bring theirs. The overlay follows the nearest bones when animated.
           "Simulate cloth while playing" (on by default) runs the cloth while an animation plays:
           the pinned particles ride on the skeleton, the rest fall and swing, held by the links and
           pushed out of the collision capsules, and the bones on them (Tie_2-6, Dyn_Hair_..._2/3)
           follow - so DK's tie and hair swing. Every tie gets it, not just the first. Jumping in the
           animation (slider, another clip) starts it again from the pose. An approximation of the
           game's Havok cloth: stiffness, damping and gravity are guessed.
           Helper bones: models with a .bphhb in Phive\HelperBone.alsarc.zs (DK, also used for
           DonkeyKongNaked) get "Helper bones" (on by default): while an animation plays, the Sub_
           bones are moved from the other bones' rotation as the file says - e.g. the top of the
           upper arm untwists with the shoulder, knees and elbows push out, finger joints bulge -
           so joints keep their shape. Each driver's turn from the bind pose is split into twist
           (X) and swing (Y, Z); the curves' values are moves in the base bone's space and turns
           about X / Y / Z (the three unnamed rotate settings).
  .bphsh   Phive collision shapes (Phive\Shape\Dcc, about 5,300 files): Havok 2022 hknpMeshShape -
           size, bounds, vertex/triangle counts and the collision materials each part uses.
           Click one and press "3D view" (or right-click) to see it, coloured by material;
           it exports like the terrain (OBJ/PLY/STL/GLB). These are what DK and objects collide
           with, not the visible models.
  .baatn / .baroc / .baudc / .baacl   sound distance attenuation (Sound\Attenuation\*.baatarc):
           .baatn presets (Near, Medium, Far, FarLog, Far6dB...) name the curves they use; .baroc
           roll-off curves (min/max distance and falloff), .baudc the ...Log falloff curves, .baacl
           distance low-pass curves. Fields ending in '?' are educated guesses at their meaning.
  .bphhb   helper bones (Phive\HelperBone.alsarc.zs: DonkeyKong, CandyKong, gorillas...): extra bones
           such as Sub_Chest_L or forearm twist bones that the game moves from other bones' rotation
           through small curves. JSON has the full data plus a 'summary' in words, e.g.
           "Sub_Chest_L (relative to Spine_2): moved by Y = curve 0 of Arm_1_L's rotation".
  .bphsc   Phive static compound bodies: all the fixed collision of one level scenario (e.g.
           ArenaLevelStageScenario01, CityLevelStageScenario01) - hundreds of collision meshes and
           boxes, each placed with a position, rotation and scale. JSON: level bounds, instance
           count, shape types, triangle totals, materials used, and an instance list (placement
           hash that links it to an actor, position, rotation, scale, triangles, materials).
           "3D view" draws the whole level's collision in place, coloured by material.
  .bntx    textures: name, size and format of each (JSON). Select one and click "Textures" (or
           right-click > View textures) to see them - filter by name, zoom with the mouse wheel,
           drag to move, double-click to fit, change the background - and save one or all as PNG.
           Switch 2 textures use a slightly different memory layout to the Switch's; both are read.
           HDR textures (BC6H) hold values the game brightens or dims with its own exposure, which isn't
           in the file. They're read as signed or unsigned as their format says (.306: DKB's skies are
           signed and were read as unsigned - DK Island's sunny sky came out red, Hilltop's around 0.008
           instead of about 1.8). They're shown brightened so their brightest 1% reach 85%, then as sRGB - the info line says
           "HDR: brightened to show". The brightness is ours; the colours and shading are the file's.
  .bflyt   UI screens and components (in Layout\*.blarc and UI\LayoutArchive\*.blarc, blyt
           folder): size, textures, fonts, materials, the pane tree (pictures, text, groups,
           parts = other layouts used as components) and groups. Select one and click
           "Layout" (or right-click > View layout): the screen is drawn from its pictures and
           text, with the parts filled in; pick an animation and Play it or drag the frame
           slider; tick panes off in the list to hide them; "Show hidden panes" reveals panes the
           game only shows during animations; "Outlines" draws every pane's box. Mouse wheel
           zooms, drag moves, double-click fits. "Save view as PNG..." saves what you see.
           Text language: the "Text:" list picks a language (English, Japanese, French...) from
           the game's message archives (romfs\Mals\<language>.Product.<version>.sarc.zs, the
           newest version found in the dump is used). Each text box gets the message whose label
           matches its pane name (LayoutMsg\<screen>.msbt). Text the game fills in while
           playing (numbers, names, which menu buttons appear) keeps the layout's sample text;
           the line above the picture says how many boxes came from the messages. Button icons
           names the game inserts show as {Name}.
           Fonts: text is drawn with the game's own fonts (romfs\Font\Font*.bfarc - the Chinese,
           Korean and Thai sets are used for those languages), including the controller-button
           and icon characters. Untick "Game fonts" to use a Windows font instead (buttons then
           show as (A), (ZL), (+)...).
           Approximation: panes drawn by GPU shaders (rounded boxes, neon outlines) show as
           half-transparent stand-ins.
  .bflan   UI layout animations (in Layout\*.blarc archives, anim folder): name, frame range,
           groups, and for each animated part (pane, material or user data) one line per curve -
           what moves (position, visibility, colour, texture scroll/swap...) and its keys as
           frame=value. Select one and click "Layout" to watch it play on its screen.
  fonts    (in Font\Font*.bfarc archives). Select one and click "Font" (or right-click > View font)
           to see every character it has (click one for details, double-click to add it to the
           sample line; type your own sample text; pick a size).
           .bfotf/.bfttf: real OpenType/TrueType fonts, lightly scrambled. JSON: family, style,
             glyph count and every character range.
           .bffnt: bitmap font (PictColor = the colour icons used in UI text). JSON: sizes, sheets
             and each character's glyph and width.
           .bfcpx: the font names layouts use (FontCaption.fcpx...): which real fonts are combined
             and which characters each one draws.
  exefs\main, sdk, rtld (type "executable"): program name and build path, build id, SDK and
           middleware versions, source file paths, exported/imported functions (C++ names
           shortened), and the readable strings (memory address + text)
  exefs\main.npdm  program settings: name, main thread, title id, the system services it may
           use, file-system permissions and kernel capabilities
  Nintendo Switch Sports Resort (NSSR) formats:
  Mii\*.dat (88 bytes)  a Mii (Switch CharInfo): id, nickname and every face / body setting.
  scft\*.otf  plain OpenType fonts (not scrambled): names, glyphs, characters; the Font viewer opens them.
  GolfSwing\*.gswg  recorded golf swings: two numbers per frame (meaning not fully known), their ranges and peak.
  BowlingReplay\*.bwr  recorded bowling throws: header, frame count, the 10 pins' flags and key frames
           (the frame-by-frame movement isn't decoded yet).
  Bake\Probe\Scene\<scene>\  baked light probes: meta.bkprmb = the grid (corner, block size, blocks),
           X_Y_Z.bkprb / resident.bkprcb = cells naming their 8 corner probes (the light values aren't decoded yet).
  Lib\NintendoSDK\IconBody.dat (NFIB)  the bodies drawn under Mii heads in icons: sizes and bounding box.
  VoiceText\...  the text-to-speech engine (ReadSpeaker VoiceText): each file identified (language, voice,
           engine version); word lists and the user dictionaries (how names are said) decoded in full.
  The extraction summary only lists formats it couldn't identify at all.

VOXEL TERRAIN
  Voxel/Const/<stage scenario>/ holds a stage's breakable terrain:
    MaterialTable.bin   the stage's numbered material list (Grass050, Rock131, Money001...)
    <part>/             one folder per terrain piece (a GUID or a name like HillLevelParts02_Default):
      Info.bin   size in voxels (x, y, z) and voxel size (1.0 or 1.2)
      vhead.bin  which 8x8x8 blocks have voxel data, listed per z layer
      vbody.bin  the voxels: solid / surface / empty counts, approximate volume, voxels per
                 material (named from MaterialTable.bin), and one line per block:
                 [x,y,z]  solid N  surface N  main materials
      ehead.bin / ebody.bin  surface edge data used to build the terrain mesh (summary only)
  Search for a material name (e.g. "Money001") to find every block that uses it.

3D VIEW OF TERRAIN
  Click any file in a terrain part folder (or the folder itself) and click "3D view" above the
  viewer, or right-click the part folder in the tree > "Open 3D view of this terrain part".
  A new window builds a smooth 3D surface of the part:
    drag = rotate, right-drag = move, mouse wheel = zoom, double-click or R = reset the view. Zooming has no stop at
    the model: keep going and the camera moves into the ground, through the model and out the other side The wheel zooms
    towards what's under the cursor, each notch 15% of the way to it, so it slows as you near the spot you're
    pointing at, wherever it is (never less than a small step, so it carries on through). Over empty space, each notch
    is 1% of the whole range (20 x the model's size on either side).
    Untick materials in the list to hide them (e.g. hide grass and soil to see what's underneath).
    "Cut off the top" slices the part at a height so you can look inside.
    "Low resolution" is ticked when a view opens so it loads quickly; untick it for full detail.
    Terrain views have a "Resolution" slider instead, with three steps (it loads again when you let go; kept by Save):
      low   (the default) - quick to open;
      high  - the finer ground (what unticking "Low resolution" used to do);
      full  - on the whole map, high plus every object: the small, common ones (grass, bushes, small props),
              the markers, the fine ground pieces and the stages' / landmarks' full models instead of their lighter
              far versions - the same as walking with 16000 x 16000 full detail (about 6,250 textures, 1.1 GB).
              Slower to open. In an area view full is the same as high (areas already load everything).
    It isn't shown while walking (walking loads full detail around you). While a view is loading, the "Low resolution"
    box and "Cut off the top" are hidden (terrain views keep the Resolution slider: moving it stops the load and
    starts the new resolution at once) and the buttons (Controls, Reset, Top, Save, the exports, Show /
    Hide all, Walk the world...) are greyed out until it's done.
    Mario Kart World: right-click TerrainArc\<scene>.tscb.json -> "Open 3D view of the whole terrain" stitches
    the terrain tiles into one landscape (low resolution: the 21 biggest tiles; high / full: 85 smaller ones).
    Right-click the ground in it -> "Open this area in full detail": a new view of the 1,000 x 1,000 units around
    that spot, built from the smallest tiles there (low resolution: a point every 1 unit; high / full: every 0.5).
    The ground is coloured with the game's own colour maps (each tile's color_mul2 layer, which every tile size
    has down to the smallest; albedo_far where it's missing), with each ground material's detail texture (grass,
    gravel, sand... from Tex\CmnTex_Tera_Product_Proc_Alb.bntx.zs) laid over it - visible when you zoom in close.
    Seas, lakes, rivers and lava are drawn from each tile's water layer (.water.extm) as flat surfaces where they
    sit above the ground, plus the "special surface" objects placed in the world (the volcano's lava pools,
    chocolate, ghost swamp... from Banc\World_Game03\WorldResident.bcett.byml.zs and their models), listed as Water / Lava / Chocolate... in
    the materials list.
    Cliffs and ice placed in the world as models (the generated cliffs of each 1000 x 1000 square, hand-placed
    cliff pieces, ice shelves and icebergs) are added too, coloured by area.
    The whole-map view uses their lighter far versions where the game has them.
    The game's merged scenery pieces (Model\Piece_Gridify_Game03_X.._Z..: the fine 4 x 4 pieces of each square in
    full-detail areas, the coarse 2 x 2 ones on the whole map) and the race courses' own models (Stage_...) are
    added too; the generated cliffs and ice walls come from the pieces. Other scenery in them (rocks,
    buildings...) is listed as "Scenery (other)" and starts hidden.
    Cliffs, ice and courses are drawn with their own textures (made small: 256 pixels in full-detail areas, 64 on
    the whole map). Models and textures are loaded on all the processor's cores at once.
    Water, muddy water and ghost swamp water are drawn by a water shader built from the game's own water
    (Model\TeraModel_Water.TeraWater and Gyml\TerrainWaterMaterialGParam\Deep / Mud / GhostSwamp), lighting aside:
    the colour by depth (the game's SubColor in the shallows to its BaseColor in deep water), see-through in the
    shallows and more solid deeper, its SolidColor at low angles, a sun glint from its roughness, foam
    (WhiteWaveColor) where it's under about 1.2 m deep, and the game's ripple texture (Tex\CmnTex_Tera_Water_Emm)
    bending the surface. The ripple size isn't in the game's files: "Water ripple size" (20-400 units, 160 at
    first) changes it at once. The ripples move: two copies of the pattern drift in different directions at
    "Water ripple speed" (0-20 units a second, 4 at first; the game's speed isn't in its files either).
    Waterfalls drawn with the game's waterfall texture (e.g. BigWaterfallJG000_B, ShortWaterFall) slide their
    texture down the fall at a rate set by the same slider (our choice too). They're see-through like water (the
    teal about half solid, the white streaks solid - our choice; the game's blending isn't in its files). While water
    is on screen the view redraws about 30 times a second for this - set the speed to "still" (0) to stop that on
    slower computers. The depth range, see-through amounts and foam depth are our choices too. Other
    water surfaces (waterfalls, the game's placed water models) get the same game colours as if 4 m deep (our
    choice: they have no depth), with the gloss following their own slope. A stage's or landmark's river surface
    (a part whose colour texture is one of the game's WaterSurface textures, e.g. Stage: RaftingRiver_A's river) is
    listed on its own as "<entry> (WaterSurface)" and drawn the same way - its own texture is the riverbed the game
    draws its water over. Graphics
    without OpenGL 2 shaders get the older water (colour x ripple, slightly see-through). The placed special surfaces (lava pools,
    chocolate...) use their models' own textures (lava: Tex\CmnTex_Special_Lava_Alb).
    "Ground: ..." (under the resolution slider) colours the ground by another of the terrain's layers instead of the
    game's colours, to see where its values are high or low: sky_bounce red (baked sun shadow: 255 = sunlit, offset
    like a cast shadow), green (baked night / artificial light, stored inverted: low = lit by lamps or headlights;
    underwater ground = 0), blue (baked occlusion from placed objects: low at tree bases, building footings, under
    bridges), all three; bake_gi, bake_light, the .hght map 1+2 (fine height detail: 120 = no change,
    follows the ground's small bumps up close, speckle on the whole map), the .hght map 3 (a signed 8-bit value: grey 0,
    red positive, blue negative; mostly 0 at full detail, on slopes in the distant squares - looks like a height
    correction between detail levels), steepness. Single values: blue (low) - cyan - green - yellow - red (high).
    Ground textures and water ripples are left off while a layer is shown.
    "Open this area in full detail" keeps the choice.
    Choosing a layer shows only the ground and the sea / lakes (cliffs, ice, courses and scenery unticked) and
    keeps the view you're looking at.
  "Light probes: ..." (MKW terrain views) shows the course's baked light probes (Env\World_<scene>.dlpr.zs: up to 4
    probes stacked above the corner of each 125-unit square, about 28,000) as dots coloured by one of their 32 values
    (blue low - red high, 1st-99th percentile) or by a set of 3 values as red, green, blue (square root, full at the
    95th percentile). The 32 values look like two lights of 4 colour sets each: values 1-12 = light A (1-3 always
    positive: bounced daylight, taking the colour of the ground around it - white over sand, green over grass, light
    grey over snow, brown over scrub, blue-green over the sea; 4-12 signed = how it changes with direction), 13-24 = light B
    (dark in open fields, red over lava, pink in Peach Stadium, yellow at farms and under the floating ship - nearby
    light sources), 25-28 = open sky (how much sky the probe can see: 25 the amount - about 1.77 = sqrt(pi), a
    whole open sky, over open sea; 26 how much is overhead - about 1.53 for open sky; 27 open to the south (+) or
    north (-); 28 open to the east (+) or west (-)), 29 = how much to fade out the sun / moon light and its
    shadow (0 in the open; about 3.5 = fully, under tunnels and in the volcano / storm / haunted areas; also high
    near the game's own lights - about 2.5-2.9 over boost panels, a ring round a buoy's lamp with a low spot right
    under it - where at night the kart's moon shadow fades away; slanting sheets behind raised rock), 30-32 = which
    way that fade increases around the probe (non-zero only at its edges; 30 up / down, 31-32 sideways).
    Full-detail areas show their own probes, larger, plus the finer probe grids of the squares that have one
    (Env\World_<scene>_X###_Z###_<n>.dlpg.zs - towns, tunnels, bridges...) as smaller dots.
  "Sound probes: ..." (full-detail areas): the course's sound reflection data (Sound\Acoustic\Probe\Game03\A_B.dapg.zs,
    32 x 32 files of 500 m, 64 x 64 cells of 7.8 m each) as dots at each record's lowest height, coloured by one of
    its fields: lowest / highest height, 2 counts, 4 values, 12 distances to the nearest surface (3 rings of 4: 1-4
    low - slightly down, 5-8 up, 9-12 steeply up; in each ring north-east, north-west, south-west, south-east; about
    214-222 = nothing in range) and for each direction how enclosed it is (0-100: about 100 under a roof or
    against a wall, 5-10 over open sea); value 1 = the distance from the sea in metres (negative out at sea,
    -7596 at the south edge, positive inland), values 2-4 = 5 / 0.2 / 1 at sea and 0 inland; the heights are the ground and 90 m
    above it; the 2 numbers (always equal) are the surface type under the probe, for the driving sounds:
    low on tarmac / concrete, grass in between, grind rails and ropes higher, highest (23) on water, see-through
    grates and at the edges where the track ends and you jump. Hover a dot for all its numbers. Which file
    number is x is worked out from the ground heights (shown on the info line).
  Landmarks (terrain views): the other objects that are always present in the world (WorldResident) -
    mountains such as the double-domed CmnObj_RoundMountain, cranes, mission gates... - drawn when their model
    files are found.
  Everything else placed in Banc\World_Game03\*.bcett and Banc\World_Game03-Free\*.bcett (free roam's objects:
    coins, item boxes...; an object at the same spot in both is drawn once) that has a model: CmnObj_ objects as
    "Props: <kind>" ("Props: Coin", "Props: StreetLight"...), any other kind as "Other: <kind>" ("Other: EffectObj
    WarioStadiumEngineSteam"...). Full-detail areas and the whole map at full resolution: all of them. The whole
    map at low / high resolution: the large ones (25 m across or more) and the rare ones (30 or fewer in the world); the first whole-map opening loads every model once to
    measure it, so it takes longer. Objects without a model: a small magenta diamond, "Markers: <kind>" (full-detail
    areas, unticked at first). Objects merged into the ground pieces (Gridify) are drawn with those.
  While walking, the list holds everything in the tiles loaded around you (not only the last one to load).
  Collectable (Mario Kart World): every P-switch, ? panel and Peach medallion is its own entry, in three groups -
    Collectable > P-Switch / ? Panel / Peach medallion > "012 at -2294, 3317" (its number in the game's list
    Gyml\FreerunCollectionListGParam\PSwitch / HatenaPanel / SpecialCoin, then where it is). Tick one, a group, or the
    whole Collectable group. One inside an island is drawn only inside the drawn island, as the island's own model
    (MissionGate002_S for Choco Mountain's and ShyGuyBazaar_00's P-switches, Coin001_A for the medallion in
    ShyGuyBazaar_01), listed once as "NNN in <island>" - so the groups count as the game does (394 P-switches,
    150 ? panels, 200 medallions). Hovering an entry gives its position and mission or sticker.
  The list's groups can hold groups of their own (a second level, opened with its own arrow; its tick switches
    everything in it):
      Object: AccelRing, Airship, Audience, Citizen, Curtain, Dash, Fence, Flag, Flower, FoodShop, Geyser, Glide,
        Guardrail, Jump, Lamp, LapGate, Mob (cars, planes and boats), Plant, Start, StreetLight, TrafficSign,
        Trampoline, Tree, Water - everything whose name starts so.
      Stage: courses sharing a name up to the first "_" (WestCity_A to _F, BigBridge_A to _D), and Rainbow Road.
      Surface: the parts of one surface object (LavaLake000_F - ...).
      Scenery: pieces sharing a name up to the first digit (Rock003_A, Rock012_B -> Rock).
      Island: one group per island (below).
    Except for Object's list, Rainbow Road and the islands, a group of its own is made only when 2 or more share it.
  Islands (Mario Kart World): the small areas you reach through a tunnel (Banc\Island_<name>.bcett.byml.zs, the _Fix
    version when there is one - e.g. Choco Mountain's and Shy Guy Bazaar's, each with a P-switch inside). Each tunnel's
    sensor in WorldResident names its IslandInfo, which names the island's file; the objects inside use the island's
    own coordinates (its middle near 0, 0, 0).
    In the game an island is a scene of its own, loaded when you go through the tunnel and never part of the world, so
    there is no place in the world to read for it. Where it's drawn here is OUR choice: first under its tunnel
    entrance, its highest point 60 m below the entrance, then moved by hand (by eye, walking the world with
    collisions off) so each sits sensibly under its tunnel and the ground around it:
        Island                 Tunnel entrance (x, height, z)   Moved by hand
        StormClouds_00         4796, 901, 4537                  down 25
        KoopaTroopaBeach_00    -91, 234, 4405                   none
        ShyGuyBazaar_00        -6576, 251, -209                 170 east (towards x 0), down 13
        ChocoMountain_00       -1919, 422, -95                  down 96
        ShyGuyBazaar_01        -6606, 251, -179                 170 south (towards z 0), down 13, turned 90
                                                                degrees clockwise (seen from above)
    The two Shy Guy Bazaar islands have entrances only 42 m apart, so they were moved apart. An island with both an
    entrance and an exit can't line up with both tunnels in the world - it was never designed to sit there - so only
    the heights and these moves were set; islands aren't otherwise turned to match their tunnels. A turned island
    turns everything in it about its own middle, each thing's own rotation with it.
    In the list they're two levels deep: the Island group holds one group per island, and each island's group holds
    its things, one entry per kind (coins, crates, its room, and things with no model such as
    SystemObj_ActorGroup_00 - a game-logic object linking a stack of three crates - drawn as small diamonds). All
    unticked at first, also when you start walking - tick one, then fly down under the entrance; an island's tooltip
    gives the entrance's position and the height its origin is drawn at. Things with no model and small things only
    load at high or full resolution, or while walking. A P-switch or medallion inside an island is listed under
    Collectable (below), not under its island.
  Rainbow Road (Mario Kart World): drawn at its real place in the world, 2,800-5,100 m up, starting just above the
    long bay bridge and climbing out over the bay (x about -1,400 to 800, z 3,200 to 7,700). The game places it
    whole: WorldResident's SystemObj_PointRainbow_01 (no position, so the middle of the map) loads
    Banc\Rainbow_00_Fix.bcett.byml.zs, so that file's coordinates are the world's. Everything in it is one group in
    the list, Stage > Rainbow Road - untick that group to hide it. Its things without a model ("marker ...",
    e.g. SystemObj_RainbowChangeSpace - huge boxes, the switch between the world and the course) start unticked. Its Stage_RainbowGround_A (a full-size, low-poly copy of
    the island, what the old fall-off glitch landed you on) isn't drawn, as it would cover the real island.
  Areas: the invisible zones (both folders) drawn as see-through boxes / balls (their Scale is half the size):
    "Area: WorldEndArea" (SystemObj_WorldEndArea - drive in and you're put back; ticked at first),
    rescue, valley / drop, keep out, course, glide and shallow-water areas (unticked at first); any other area
    kind as "Area: <its name>" (blue, unticked). Colours run from coral (out of bounds) through orange and yellow
    to green (course); see-through with stronger edges; in a full-detail area they're cut off at the area's edges.
    Right-click an area (or the Area group, or one of its groups, for all of them): "Draw solid" / "Draw
    translucent" switches it between see-through and solid, and "Only lines where it meets the ground" hides it
    and draws coloured lines where its shape meets the top of what's shown - the ground, or a cliff, building or
    tree standing on it (worked out at the ground's own points, so as fine as the resolution shown; hiding entries
    moves the lines to what's left; choose it again to go back). Kept by name through reloads. While walking,
    solid works; lines on the ground are only in the normal 3D view.
  The materials / parts list is a tree: entries sharing a group ("Props: Coin", "Props: StreetLight"... ->
    "Props"; terrain ground materials -> "Ground"; "Lava" with "Lava: walls"...) sit under one row with the
    group's name and count. Every placed object, course, landmark, cliff and special-surface part has its own
    entry, named by the game's own name and grouped by kind: Stage (Stage_ courses), Object (CmnObj_ objects), Other
    (other prefixes), Landmark, Cliff (all areas, incl. ice), Iceberg, Scenery (merged ground pieces), Surface (the
    special-surface objects and SFC... surfaces, one entry per object and part: "Surface: Lava000_A - <part>"),
    Marker (no model), Road (road meshes, one per 1 km map square: "Road: Game03_X04_Z12"), Area
    (the game's area names: "Area: WorldEndArea" = free-roam out of bounds, coral), Ground (the terrain materials). Its tick shows or hides the whole group (a coral box with a dark square: only some shown); click its
    arrow (first column) to open or close it. Finding text opens every group. Counts are short: 9999, 12K, 1.3M.
    Hovering an entry shows the game's own name(s) for it: the terrain material, a model part's full shape / material name, or the
    placed objects drawn as that entry with how many are placed. Right-click an entry > "List what this entry draws" for the full
    list in a window you can copy from (Ctrl+A selects all), including the ground-piece parts' own names. The # column is the view's own entry number
    (the order entries were met while loading), not the game's number.
    A view can have up to 4096 entries (was 255), names up to 63 characters.
  In terrain views everything is its own entry in the materials list (ground, water, cliffs, courses, scenery,
    landmarks, each kind of prop, areas) - tick or untick any of them; the choices are kept when the view
    reloads (next area, resolution, layers). Choosing a ground layer shows just the ground and the sea.
  Full-detail areas have an arrow labelled N, S, E or W just beyond each edge: click one to load the next area in the same window (same view and
    choices).
  "Controls" opens a window listing the mouse and keyboard controls; it can stay open. At the bottom left: the
    place under the cursor - on terrain maps the game's world coordinates in metres (0 = the middle of the map),
    the height and the 125 m square (the X / Z in the probe file names); right-click the ground to copy them.
    Right-click the ground > "List placed objects near here" lists every object placed within 200 m (from all of
    Banc\World_*\*.bcett.byml.zs), nearest first, with x, y (height), z, the folder and file, whether its model
    file exists (or can't be read), and what this view did with it: [drawn: <the list entry to tick>] or
    [not drawn: why] - to find things the viewer doesn't draw.
    Placed objects get the model the game's own settings give them (System\GymlArchive: the actor's ActorGParam,
    following $parent to its ModelInfoRef, then the model info's Fmdb), so objects that borrow another object's
    model are drawn too (e.g. MissionGate001_S uses MissionGate000_S); the name-based guess is the fallback.
    Areas are drawn in the shape the game gives them (PrimitiveType: Cube = box, Sphere = ball, CylinderHighRes =
    cylinder, round across its width and its height along its own up axis), not by their name; the objects near
    list shows each object's [shape: ...]. Objects without a model that have a box, ball or cylinder shape (warp pipe zones,
    trigger boxes, the heliport point...) are drawn as that shape too (see-through, under Marker, full-detail areas);
    the others stay small diamonds.
    Collectibles come from the game's own lists (System\GymlArchive\general_format.Product_*.sarc.zs,
    Gyml/FreerunCollectionListGParam/): "Marker: PSwitch" (the 394 P-switches, CmnObj_MissionGate000-003_S),
    "Marker: SpecialCoin" (the 200 Peach medallions, CmnObj_Coin001_A) and "Marker: HatenaPanel" (the 150 ? panels,
    CmnObj_HatenaBlockPanel000_A). Each is drawn as the game's own model at its real size and turn, on the whole
    map and in area views. The size slider under the options ("P-switches, ? panels, medallions") enlarges them
    from real size up to 100 times (fine steps at the small end), from each one's lowest point so it stays on its
    ground; the view updates a moment after the slider stops (kept by Save). Hover over one for what it is,
    where, and its mission (text, time limit, sticker) or sticker. The entry's tooltip gives the list file, how many
    are in view and the objects.
    The sticker's picture shows just below that hover tip (P-switches: the mission's reward; ? panels: their own),
    from romfs\Tex\CmnTex_Sticker_<sticker>_Alb.bntx.zs, cut to shape by its _Msk.
    P-switch missions: each placed P-switch names its mission (Dynamic.WTAType -> Gyml/WTAMission/<mission>.
    game__WTAMission.bgyml: MessageId, LimitSec, RewardStickerId). The sticker id is the 32-bit MurmurHash3 of the
    sticker's name (Gyml/StickerInfoGParam/<name>), and the mission's text comes from Mission.msbt in
    romfs\Mals\USen\MsgMain.msarc (EUen / AUen if there's no USen). Right-click a collectible entry > List what this
    entry draws: every one with its position and its mission (text, time limit, sticker) or sticker (? panels). The
    objects-near list shows the same for each P-switch / ? panel / medallion found there.
    Islands: small areas of their own entered by a tunnel (Banc\Island_<name>.bcett.byml.zs and _Fix). The
    tunnel's sensor in WorldResident names its IslandInfo, which names the island's Banc. Collectibles inside an
    island (two P-switches: Island_C_00 in Island_ChocoMountain_00, Mission_WT_DT_14 in Island_ShyGuyBazaar_00) have
    the island's own coordinates, so they're drawn at the island's way in and listed as "inside <island>".
    With a light probe entry chosen, hovering a dot outlines it and shows its actual number(s) in a tip by the
    cursor (the colours are relative: blue and red are the lowest and highest in view, given on the info line).
    The dots grow as you zoom in.
  While a 3D view loads or builds for more than a moment, a status line and progress bar over the bottom of the
    view show the step (ground tiles, placed objects, models / placing / areas x of y, ground pieces, textures,
    probes, building the surface %).
  An area opened in full detail from a view opens at that view's window size (maximised if it is).
  A drop-down choice too long to show scrolls slowly while the mouse is over it.
  The left-hand panel can be made wider or narrower by dragging the gap between it and the view; its width and the
    list's column widths are kept with a saved view. "Controls" (beside Reset) opens the controls window.
  "Save" (beside Reset and Top) keeps how a 3D view looks - the camera (zoom, angle, position), the options
    (resolution / textures, ground layer, probes, sounds, animation, colours, check boxes, list order), the sliders
    (cut, collectibles' size, water ripple size and speed, a paused animation's frame) and every ticked / unticked
    list entry - in saved_views\ beside ns2dig.exe, one file per object or area. Opening
    that object or area again shows it exactly like that once it has loaded (nothing saved: the usual start). Closing
    a window with X after changing a saved view asks whether to save over it.
  "Top" (or T) looks straight down on anything in the 3D view (terrain maps: the world's square in the
    top-left corner; anything else centred); "Reset" (or R / double-click) goes back to the starting view.
  "Walk the world" (Mario Kart World's whole-world view): see the world from inside it, the right way up, at a
    tall person's eye height ("Player height" sets it: 1 to 10, 3.5 at first), dropping in just above the middle of the map. Click the view to look around with the mouse; WASD moves,
    Space goes up, Shift down, Ctrl is faster, the scroll wheel or "Walking speed" sets the speed (10x at
    first, 1x a notch, 1x to 100x); Esc lets the mouse go. Where you are shows under Show all / Hide all.
    Around you the world loads in full detail (everything the "Open this area in full detail" view shows: scenery,
    placed objects, collectibles, water) and the rest of the world stays at low detail. As you move, the next square
    loads in the background (the old one stays shown meanwhile). "Full detail around you" sets the square's size
    (500 x 500, then 1000 x 1000 to 16000 x 16000 in steps of 1000; 1000 at first): bigger looks further but takes
    longer to load and uses more memory. The list on the right shows the square's
    parts; untick any to hide them. Unticking "Walk the world" goes back to the whole map (it loads again).
    Graphics memory for textures: the info box's "Textures:" line (e.g. "Textures: 3,812, ~650 MB GPU") shows how
    many the view holds and about how much graphics-card memory they take. It depends on how many different textures are in view, not on the area - the
    world reuses the same ones (coins, item boxes, trees, snow), so it climbs fast at first, then levels off.
    Measured on Mario Kart World 1.8.0 with the default ticks:
      16000 x 16000 (the whole Game03 map): 6,250 textures, about 1.1 GB - the most any setting needs
      Smaller areas need less.
    The view holds up to 16,384 textures (about 2.6 times the whole map). If that ever fills, the line says how
    many didn't fit (those are drawn without their texture). Walking keeps textures it has passed so going back
    is quick, and lets go of unused ones when the table is three-quarters full.
    "Collisions (C)" (on at first; C turns it on / off): what's drawn near you is solid - you walk with gravity, Space
    jumps ("Jump height" sets how high), Ctrl runs, you slide along walls, step up kerbs and fall off ledges. Space twice quickly flies (Space / Shift
    up / down); flying down onto the ground lands, Space twice in the air drops you. Water isn't solid (you walk on
    the bottom); anything unticked in the list isn't solid either. Under the list: walking or flying, collisions on / off and your height above the ground, and
    three boxes x, y, z - where you are (y = the height of your feet). To warp: Esc (to free the mouse), click a box,
    type the place (Tab moves to the next box) and press Enter. Nothing stops you warping into a hill: turn collisions
    off and fly out. With collisions off you fly through everything,
    also under the world (to see the islands drawn under their tunnel entrances) and out past the edge of its square.
    B tints the far-off, low-detail part of the world red (to see where full detail ends).
    Save while walking makes a save point: where you are, which way you look, collisions / flying, the sliders
    (including Water ripple size and speed) and every tick. Ticking Walk the world again starts there. Without a save point, walking starts with the Area group
    off and only the P-switch, ? panel and special coin markers shown.
  "PNG (view)" saves the 3D view exactly as shown, at the window's size (the name includes the ground layer).
  "PNG (all)" saves the whole model from the angle you're looking at it, filling a large image (8192 pixels on its
  long side). Only the angle counts - not where the camera is or how far you've zoomed - and it's drawn flat (no
  perspective, so far parts aren't smaller), cropped to what's drawn. Hidden entries and the top cut are left out,
  as in the view. Not while walking.
  Batch export (from the file tree): Ctrl-click adds or removes an item, Shift-click selects a run of rows; then
  right-click one of the selected items. "Export 3D files" (GLB / OBJ / PLY / STL), "Export PNG (view)" and "Export PNG
  (all)" work on the selected items that have a 3D view; the rest are left out (the heading shows how many count), and
  the three are greyed when none do. You choose one folder; each item is opened in a 3D view, saved there without
  asking (named as the single export would name it - a file of the same name is replaced) and closed, one after
  another. Each is saved as it first opens: default ticks, camera and resolution. Closing a window by hand skips that
  one; "Stop the batch export" in the same menu stops after the current one.
  The batch writes batch_log.txt into the folder: one line per item (saved or not, the memory the program is using
  afterwards, the GDI and USER handles in use, the file, and why if it wasn't saved). It stops by itself when the
  computer gets low on memory (under 1.5 GB free or 90% in use). An item that can't be saved is logged there and
  the batch goes on with the next (.370: it no longer stops after 10 failures in a row).
  The same menu has "Export sounds as WAV..." and "Export videos as WebM..." for the selected sound files (.bwav /
  .bars) and videos (.webm), greyed when none are selected. No window opens: each file is written straight into the
  folder you choose - every sound of a file as a WAV (named as the sound player's "Save as WAV..." names it: a .bars
  sound by its own name, a .bwav by its file's; a .bars sound that holds only the start gets its full sound from the
  Stream folder, as the player plays it), each video as the game's own WebM, not re-encoded. Files of the same name
  are replaced. Sounds and videos inside an archive are left out (the players only read loose files). It writes
  batch_log.txt, and stops on low memory, as above.
  Exports from a folder (.370): right-click a folder (or include folders in the selection) and choose any of these
  exports; the folder and all its subfolders are looked through for every item of that kind (a folder that is itself
  one item - a model's folder, a stage - counts as one and isn't looked inside). Before the save folder is asked for:
  "Keep the folder structure" (each item's files go into the same subfolders as in the file tree, starting with the
  right-clicked folder's own name) or "Put everything in one folder" (a file of the same name replaces an earlier
  one). For sounds, when BARS files were found, also: "BWAV files only" (each .bwav as one WAV, the BARS files left
  out) or "All sounds, including those in BARS files" (the .bwav files plus every sound the BARS files hold or refer
  to). Those choices are OUR additions, not anything from the game files.
  "Height map" (the world's terrain view only): the whole world's heights stitched from every .hght tile into one
  16-bit greyscale PNG - choose 4096, 8192, 16384 or full detail (the finest tiles' spacing, ~0.49 units a pixel;
  very large and slow). The game's own height values (0-65535 = 0 to 2000 units), column 0 = the smallest x, row 0
  = the smallest z; squares painted big to small and sampled smoothly, as the 3D view does. A .txt beside it gives
  the size, units a pixel, the corners' game coordinates and the height scale. Saved in the background - the
  info box shows how far it's got; closing the window stops it.
  Its menu has two halves: "Ground only" (the terrain's own heights, as above) and "Ground + everything shown":
  the same, raised wherever a model shown in the 3D view is higher - cliffs, rocks, buildings, trees, bridges,
  water (not areas or markers; hidden entries left out). The models come from what's loaded in the view, so load
  it at full resolution first for the most. Beside it, <name>_objects.png (8-bit): white where the height came
  from a model, black where it's the ground. Models above the height range (Rainbow Road) are capped at 65535.
    (Build .106 kept a "tex_cache" folder next to ns2dig.exe; it isn't used any more and can be deleted.)
  "Export 3D file" saves the part (at the current resolution, without hidden materials):
    Mario Kart World terrain: everything ticked goes in - ground, water and lava, cliffs and ice, courses and
    scenery - with the colour map as vertex colours, the ground / water / scenery textures as shown in the window
    (GLB: embedded; OBJ: PNG files beside it), drawn from both sides, water a little see-through. One part per
    material (and per texture for placed models). The message at the end lists what went in.
    GLB  one file with colours (binary glTF 2.0): Windows 3D Viewer, Blender, Unity, Unreal,
         Godot, web viewers. Each material is a separate named part, so it can be hidden or
         recoloured; gold and metal materials are a little shiny. Models keep their colour
         textures (embedded as PNG); fur cards use the opacity map as alpha.
    OBJ  opens in most 3D programs (Blender, Windows 3D Viewer...); a .mtl file with the
         material colours is saved next to it, and faces are grouped by material. Models
         also get their colour textures as <file>_<texture>.png beside the .obj.
    PLY  compact, with a colour per vertex (MeshLab, Blender, CloudCompare)
    STL  for 3D printing: no colour, Z up, resting on z = 0. Sizes are in game units
         (1 voxel = 1-1.2 units), so scale it down in your slicer. Parts are closed solids;
         a few edges where two surfaces just touch may be reported and auto-repaired by the slicer.
  The cut slider isn't applied to exports (a cut would leave the model open).
  The 3D view reads the terrain from your original game dump, not the output folder, so the dump
  must still be where it was when you extracted the scan. If it has moved, you'll be asked for the
  new location (remembered in ns2dig.ini). Works with scans made by older versions too.
  (.375) Choosing the new location - when asked, or with "Locate the game dump folder..." in a file's right-click
  menu - now also updates the Game folder box and the scan list's link to that folder, so picking the scan again shows
  the new folder, and browsing to the new folder opens this scan.
  Decoding the voxels makes extraction slower (roughly 2 MB of terrain per second).

  Voxel objects (ObjectData\Voxel\<name>.alsarc.zs - Fractonium NPCs, breakable pieces, boss
  parts, the DK amiibo body...) open in the same window: click a .vgeob file inside one, or the
  archive folder, then "3D view" (or right-click > "Open 3D view of this voxel object"). Each
  .vgeob layer (Rock_Type_.., Soil_Type_.., Dummy000...) shows as one material. The grid size comes
  from Voxel\Geometry\<name>.alsarc.zs in the same scan, so that folder needs to be extracted too.
  Some of these archives also hold a .hgeob file: the object's surface as edge crossings with a normal at each
  (Hermite data - what a mesh with sharp edges is built from). The extractor reads it into JSON (how many surface
  cells and crossings); the 3D view still builds the surface from the .vgeob files.

  Layer maps (Donkey Kong Bananza): select a stage's placement file, romfs\StageData\<stage>.alsarc.zs
  (e.g. HillLevelStage.alsarc.zs - the folder or the .byml inside), then "3D view". Any file in StageData opens this
  way, cutscenes (Demo...) and prefabs too. Those have no terrain (no VoxelField): only their placed objects are shown,
  each where the file places it. A cutscene's actors and scenery are its DemoObjList; the file puts every one of them at
  0, 0, 0 (where each really stands comes from the cutscene's animation, which isn't read), so they're drawn on top of
  each other there. The cutscene itself (its animations and
  camera moves) isn't played. The info box says "Note: this stage has no terrain".
  About 110 stages (challenge, Versus and Bonus stages, e.g. AppearLavaStage) name a voxel field that isn't in the dump
  (no Voxel\Const folder for it): the game builds their terrain when the stage loads, from the stage's VoxelObjList.
  For those the app draws that list instead - its "write" shapes (CubeWrite, HexPrismWrite...) as solid shapes the size
  of their Scale in their MaterialType's colour (a box for a cube; anything else as a cylinder - our stand-in), and its
  voxel parts. Its erase / dig shapes (CubeErase, SphereDig...) are NOT cut away - they're in the list as "Not applied:
  ...", unticked, so you can see where they would cut. So the terrain is approximate; the info box says so.
  Some enemies are a model on a voxel body whose size the game sets from the placement (their pack's voxel part says
  IsAssignSizeByProgram - e.g. BattanWall). For those the Scale is the body's size: the model is drawn at its own size
  and the body as a box that size, standing on the placement point, in its MaterialType's colour (listed as
  "Object: <name> (voxel body)"). Where the model sits on the body is our reading.
  A voxel part whose pack says the game generates its shape (InitShapeType Primitive, PrimitiveType Cylinder / Box -
  e.g. the Canyon's turning rock pillars, WildLevelFragmentRotateParts00 / 01) is drawn as that shape the size of its
  Scale, standing on its placement point - even when a voxel object of the same name is in the dump (that one is the
  editor's stand-in, labelled unused). The size and where it stands are our reading. The whole layer
  opens in one piece:
    - the terrain: every voxel field the stage places (Voxel\Const\<scenario>\<field>), each at its
      place and turn from the stage file. The game has already built the layer's pieces, digs and
      erasers into these fields, so what you see is the layer as it starts.
    - "Scenario N: ..." (above the list) picks the layer's state: before / after clearing it, after
      the ending, Emerald Rush... (the names are ours, from the game's Japanese labels). Some
      scenarios share their terrain (Hill: 2 uses 1's, 5 uses 4's); objects differ.
    - the list has three categories: Material, Collectable and Object (Surface object too, when the layer has
      them). Right-click a category or sub-category for everything it draws: each entry with the game names
      of what it draws, in a window you can copy from (as for a single entry).
    - How much of each material the layer holds: hover over a Material entry for its volume in m³ (voxels times
      their size, in game units): as terrain voxels, as a terrain voxel's second material, and in voxel objects'
      layers. Each terrain voxel holds a material and most hold a second one too; only the first is drawn. The info box lists the second materials, biggest first, and voxel-object layers left
      with no cell of their own (another layer fills the same place). A material found only that way is in the list
      as "(blended only)" or "(inside other layers)" - there's nothing of it to draw, so ticking it changes nothing.
      Our reading: what the second material is for isn't known - two of Lagoon's biggest second materials are
      labelled in the game's files "for adjusting priority" and "high priority", so it may decide which material
      shows where two meet. The volumes count every voxel that holds some material, not how full it is.
    - Hovering over a Material entry also shows the material's own label from the game (its
      Voxel\VoxelMaterial\<name>.vmat: e.g. 【貯水湖の階層】土01_珊瑚), our English for it ("[Reservoir layer] soil01,
      coral") and its material type. The English is ours: a word-for-word table of the words these labels use
      (dkb_jp.h), with the layers named literally (Reservoir layer = Lagoon); a word not in the table is left in Japanese.
    - Material groups the game's materials under plain names - Gold (Money...), Dirt (Soil...),
      Wood (Tree...), Boom rock (Bomb...), Water (Water / HardWater), Bedrock (BaseRock), and the
      game's own name for the rest (Grass, Rock, Mud, Sand, Crystal, Apple...). The grouping and
      names are ours. Untick a group or one material to hide it. The count is voxels.
      Each material is drawn in the game's own average colour for it: Voxel\VoxelMaterial\<name>.vmat.zs
      (AverageTextureValues - the average of its albedo texture), so Hill's grass is the game's dark
      blue-green, not a bright green. Materials without that file keep our colours.
      With textures shown, each material also gets its own texture (the .vmat's BaseColorTextureName,
      romfs\Tex\<name>.bntx.zs), laid on from above or from the side. The game blends three such
      projections; the map picks one per point, so a few strips where the slope turns look stretched.
      One repeat every 4 m is our guess.
      Models the game draws with these voxel materials (gold rocks, breakable parts, lamps, grass clumps - their
      own texture is a placeholder, CommonDummyTexture) get the same textures: the game picks it by the model's
      material name, Mt_Grass00 = the stage's grass slot 0, Mt_Replace = the material the placement gives. "Gold"
      isn't one of the game's material types; it's read as Money (our guess).
    - Collectable: bananas and fossils, from the game's lists for the layer, drawn as their game models (the
      actor's ModelArcName: BananamondSub / BananamondBoss / BananamondChip; Hilltop's fossils FossilHill ->
      FossilAmmoniteSub), turned as each placement says (its Rotate: a fossil lies on its surface), without their
      damaged versions; the hanging stalk only on hanging bananas, which hang from their place: the model turned so
      the stalk's big flat end (47 degrees off straight up in the file) faces straight up against what it hangs from,
      its middle at the place (our reading).
      Their colour: the bananas' colour texture is an olive green and the rainbow diamond on top (the game makes the
      bananas a glowing gold in its shader, with a rainbow sheen); the map draws the banana part as a gold ramp by its
      brightness - dark orange-gold to pale yellow, our colours from the game's artwork - and keeps the diamond's
      rainbow (where BananamondSubBody_Msk.0 marks it). A reward drawn at the thing it comes from is unturned. A model that can't be found falls back to a yellow diamond / white box.
      The size slider scales them about their base (1 x = the game's size). Every layer starts at 1 x (.306); if
      you've moved the slider, your size is kept when you choose another layer. (Before, DK Island started at 2 x
      and that was kept for the next layer, so bananas and fossils sat too high.)
      Lists: BananamondInfoList, FossilList. A banana given as a reward (a challenge, a timer, an NPC)
      is shown where that thing is, as the plain banana (our choice): "Banana: reward from <object>". The count is markers. Bananas
      in the layer's separate challenge courses aren't on this map.
      Hover over a banana or fossil to see what it is and where (x, z, height). The slider
      "Bananas and fossils: N x marker size" (under the list) makes them bigger or smaller (1-100 x
      a 3 m marker; 1 x at first) without loading again.
    - Breakable parts the game makes as a plain shape (InitShapeType Primitive, e.g. HillLevelFragmentParts03)
      are boxes the size of their Scale, listed under Objects in their material's colour. The game names
      HillLevelFragmentParts03 a cube (its actor label) and has no geometry file for it, so a cube scaled
      by Scale is its shape; whether it sits centred on its place (as drawn) is our reading.
      A part whose settings say PrimitiveType Cylinder (HillLevelFragmentRotateParts00) is a cylinder Scale X / Z
      across and Y tall, drawn the same way.
      A box whose placement names its material as MatName_Type is read too, and one with UseGroundMaterial takes the
      voxel material of the ground straight under it (its own entry per material, "Object: <name> (<material>)") (.308).
    - The hand-slap sign (HandSlapVoxelObj, ハンドスラップで伸びるボクセル - its model HandSlapMark): its colour texture
      (HandSlapMarkBody_Alb) is white-grey foil with fine grooves; the game's shader gives it a rainbow sheen that shifts
      as you look at it (pink / teal). Drawn with one fixed, soft rainbow sweep across the texture, grooves and light /
      dark kept (.309) - the colours and pattern are ours. The voxels it raises when slapped aren't drawn.
    - Models whose material is plain "Mt_Body" with a placeholder texture (StoneMonument) take the placement's
      material texture. Puddles are drawn see-through, as the game's puddle material says (it lets 75% of the
      light through over a near-black colour): a faint dark film. Fake shadow models (material Mt_Shadow, e.g.
      HillLevelModel09) start unticked. Models in material Mt_Void (LevelCommonModel28, a gold structure) take the
      material of the voxel part placed with them (there: LevelCommonParts13, gold) - our reading of "void".
    - The terrain and the voxel parts are placed with each voxel's sample at the middle of its cell (half a voxel
      from the box's corner): checked against the game's surface objects, which then sit on the ground.
      Up / down, a field an even number of voxels high sits half a voxel (0.6 m) lower (.303): measured from the voxels
      under things the game stands on the ground - Hilltop's main field (191 high) was 0.0 m off, DK Island's (266)
      and Hilltop's deep field (166) 0.4-0.5 m too high (NPCs, barrels). Our reading; sideways is left as it was.
      At Low / High resolution (2 x 2 x 2 voxels a point) each point of the surface is moved onto the full-resolution
      surface along its main facing (.303), so the ground is at the same height as at Full on every layer.
    - Height map (beside PNG (view) / PNG (all)): a 16-bit greyscale PNG of the layer seen from straight above, over
      the terrain fields' square - each pixel the highest surface there (caves and overhangs show their roof).
      Terrain only (the Material entries shown) or everything shown (objects, models, water too; not markers or
      grey boxes), at 1, 0.5, 0.25 or 0.125 m a pixel. 0 = nothing drawn, 1-65535 = the lowest to the highest
      height found; a .txt beside it gives those heights in metres and the map's edges in game coordinates.
    - Objects near here (right-click the view) also names the surface you clicked (.304): the nearest drawn point within
      3 m, its list entry, and what made it - a terrain field (its Id), a placed model or a placed voxel part (its
      name and where it's placed). Markers, boxes and surface objects aren't recorded.
    - The sublayer box (under "Walk the layer", above the scenario box): every sublayer in the game's order, as
      "SLn: <the layer's English name>", with "DLC: DK Island" first and "Boss: Banandium Root Tower" / "Boss: New
      Donk City" last (those labels and the order: your choice). The numbers come from each layer's
      BananamondInfoList (its "Floor" entries, FloorNum) and the game's English text (Mals USen.Product: MapElevator
      "SL100 Lagoon Layer", the Emerald Rush hints "SL903 Sinkhole"); sublayers have no names of their own in the game
      ("Sublayer 101"), so each shows its layer's name. Choosing one opens its layer's stage
      (StageData\<stage>.alsarc.zs - the update's copy, else the base game's, else a DLC's) as the 3D view button does
      (scenario 1, the usual ticks). One stage holds all its sublayers, so a sublayer of the stage already shown only
      moves the camera. The camera goes to the sublayer's own map box (the stage's MapCameraBorderArea whose Floor is
      the number; we read its Scale as half the box's size - our guess); with no box, the whole stage. If a stage's
      file isn't in the dump you're told which. Files are looked for in the update, then the base game, then each
      DLC's romfs (dlc\<id>\<version>\romfs) - DK Island's stage is in the update but its terrain
      (Voxel\Const\IslandLevelStageScenario01...) and other files are in the DLC's folder. Double-click / R goes back to the chosen sublayer's view.
      The sinkhole stages are in the box too, as "> Interval<From><To>Stage" (their file names), each placed between the
      sublayers it takes you from and to (your choice of placement). Which two layers each joins is read from its name -
      our reading; the stage files don't say. IntervalStaffroll / StaffrollReverse aren't listed (their names don't say
      what they join). Choosing one opens its whole map.
      The first sinkhole's two cutscene stages, "> DemoSinkholeFirst" and "> DemoUnderground", are listed after SL10:
      from Ingot Isle Cave-In the first sinkhole plays these two, then you're in the Lagoon Layer (SL100) - checked in the game.
      "> DemoPaulineTakeAway" is listed after SL1204 (the cutscene where the eel takes Pauline to the Groove Layer, SL1300 -
      checked in the game).
      "> IntervalSkyDivingBossStage" follows it: the sky-dive inside the eel's stomach that carries on from that cutscene
      (checked in the game).
    - "Walk the layer" (under the list, as "Walk the world" for Mario Kart World): see the layer from inside it with
      the same controls - click the view, mouse to look, WASD, Space / Shift, Ctrl, the scroll wheel or "Walking
      speed" (1x at first here), "Player height", "Jump height", "Collisions (C)", Space twice to fly, the x / y / z
      boxes to warp, and the save point (a saved place comes first). Hilltop starts at x 132, y 80, z 352 (your choice,
      .294), Ingot Isle (SL1) at x 0, y 6, z -89 facing south (your choice, .323 / .326), Ingot Isle Cave-In (SL10) at x -155, y 28, z 18 (your
      choice, .325), Lagoon (SL100) at x -2, y 61, z 409 (your choice, .332); other layers start 20 m above where the game puts the player (the scenario's PlayerList,
      PlayerGorilla) and drop down. The game's sky model (e.g. HillLevelSky00) is ticked while you walk (unticked
      again after, if it was) and there is no blue sky or haze - the blue sky in Walk the world is our choice for
      Mario Kart World; the sky model isn't solid. There are no squares to load: the whole layer is already loaded.
      Solid (our choice): what's drawn and ticked - the terrain, voxel parts, models and objects; not the surface
      objects (grass, plants), the banana / fossil markers, the grey "No model" boxes, or water. These are the drawn
      shapes, not the game's own collision (which we don't read), so some things you could walk through in the game
      may be solid here and the other way round. Falling 200 m below the layer puts you back at the start. Sizes are
      the game's metres. Each layer / scenario keeps its own save point.
    - Right-click an entry in the list > Zoom to this entry (or a category > Zoom to this category): the view moves and
      zooms so what it draws fills the middle, at the angle you have - for tiny or far-off things (an unticked entry
      is ticked first). The view still turns about the model's middle afterwards.
    - Right-click the map: Copy coordinates (x, y, z of the point under the cursor), or List placed objects near
      here (100 m across the ground): every placement in the open scenario's lists, nearest first, with its
      position, list, material, the game's own label and what the map drew it as.
    - Names in the game's own Japanese (some DKB objects' model names, e.g. DoorOneWayUpCircle's model
      一方通行円形ドア（天面）, "one-way round door (top face)") show as Japanese in the list, its tips, the
      details box and the nearby-objects list. (Up to .286 they showed as garbled Latin letters.)
    - The distant view (HillLevelDistantView00, unticked at first): the far mountains with their own textures; the
      near hills in the grass its actor names for them (MaterialFittingParam: Mt_Hill00 -> Grass052); the cloud sea,
      its flat 8.5 km disc (part Mt_Black, no texture), in a flat pale pink; and its sub-model HillLevelModel08, the
      cloudy floor just under the layer's outline (material Mt_MapFog), in the game's cloud pattern from a dusky pink
      to a pale pink-white. (The pinks are ours - the game colours both with the stage's fog light.)
      The sub-model has its own entry (Object: HillLevelModel08), unticked with the distant view. The files put the
      disc at -30 and the floor's top at -29; 1 m apart they shimmered into each other, so the disc is drawn 3 m lower
      (our change).
    - The sky (Object: HillLevelSky00 (sky), unticked at first): the model the scenario pack names as the stage's sky
      (Stage/Component/Graphic, SkyModel). A hollow sphere of radius 6000 m, facing inwards, with its sky
      texture drawn unlit (its material has no lighting of its own), plus the model's ring of far banana roots.
      Its colour is the material's HDR texture (HillLevelSky00Sky00_Hdr, pale cream-yellow); its other texture
      (Sky01_Alb) is masks packed in the colour channels, not a colour (it drew purple clouds in .285). The game
      sets the brightness with its own exposure, so the map scales the HDR values to 0.85 at their brightest
      (our exposure). DK Island's sky (.306): IslandLevelSkySunny00 (a half sphere of radius 5000 m, blue with
      clouds - IslandLevelSkySunny00_Hdr) or IslandLevelSkySunset00 (orange sun glow - IslandLevelSkySunset00_Hdr),
      whichever the scenario pack names; any part drawn with an HDR texture is treated as the sky, and its small
      sun plane is drawn as the model has it. Ingot Isle (GroundLevelSky00, radius 15000 m) and its Cave-In
      (UnderLevelSky00, radius 4000 m) have only the HDR texture and no colour texture: that HDR texture is the
      sky's colour too (.329; before, they drew untextured); a part like that keeps its opacity map, so the moon cards
      (Mt_Moon00, GroundLevelMoon00_Opc) are cut out round the moon (.330). The
      files give it no position; it's drawn round the world's 0,0,0 like the distant view (our choice - the game may
      keep it centred on the camera). Only its inside is drawn, so from outside it's an open bowl round the layer.
    - Objects that are only inside another object's Links (.298): the stage file keeps a linked object whole inside
      the object that links to it, not in its lists (DK Island: about 1,280 - decorations, breakable parts, NPCs, the
      Banandium chip spots; Hilltop: about 580). They're placed like the listed ones now (a copy of a listed object,
      same Guid, isn't drawn twice); the info box counts them. RandomPutSelector picks only some of its linked
      choices (PutNum of them) at random while you play - every choice is drawn here.
      A moving object's path stops (its KeyMoveNext links - the same object again at each stop) aren't drawn
      as objects (.305; before, Hilltop's banana platform was drawn 7 more times along its route); anything else
      linked inside a stop still is.
      An area linked from an object (a plain Area shape - DK Island's OceanMaskArea, which by its name opens a hole
      in the sea there, and the 7 DKFamilyEventArea zones for the DK family gathering event) isn't drawn, like the
      AreaList areas (.306; before, they were "No model: Not found: AreaCylinder").
      The world's end (WorldEndBorderArea, 世界の果てエリア - DK Island has one) is drawn like MKW's out-of-bounds
      zones: a see-through red cylinder, unticked at first (.308), not solid when walking (.306). The game gives it as an
      AreaCylinder at 0, -80, 200 with Scale 160 x 110 x 160. Reading a Scale unit as 5 m (radius 5 x Scale X, 5 x
      Scale Y above and below) is our choice (.307; .306 read it as metres - 160 m, a third of the island): it puts
      the wall 800 m out, just inside the sea disc's 905 m edge, and fits Hilltop's hanging banana, whose attack zone
      (Scale 3 x 6 x 3, centred 30 m below it) then reaches exactly up to the banana. It runs from height -630 to 470.
    - Fake shadows (.298): a model made only of a Mt_Shadow part (HillLevelModel09) is unticked at first; a model
      with a shadow part and other parts is ticked and only its shadow part is left out (DK Island's
      IslandLevelDecoModel150, IslandLevelModel13, IslandLevelBlowBreakParts15 were unticked before - our reading).
    - A model's per-material fitting list (MaterialFittingParam TargetMaterialList) is read in full (.298: only its
      first 8 were used - DK Island's distant islands list 14, so 6 of them drew untextured).
    - Actor packs, helper bones and the GYML archives are read from the update's copy first (.298: they were read
      from the base game's copy first, against the update-first rule), then base, then a DLC's.
    - The figures ("Object: Figure..." - FigureKongStyle...) have their own sub-group, ticked at first (.313; unticked
      before - both your choice).
    - The first view of a layer without a map box (DK Island) fits what's shown, leaving out the sky, areas and DK
      Island's sand plains round the island (IslandLevelModel48 / 50 / 51 / 53 - they run far past the sea; still
      ticked), so it starts on the island and the sea disc (.313, our choice of what to leave out).
    - The sea (DK Island's IslandLevelModel68 - not in the stage file: it comes in as a sub-model of another object; .301
      handles it there too, part Mt_Ocean00: a 1.8 km disc 10 m deep with no colour texture - the
      game draws it with its water shader): its own entry "Object: IslandLevelModel68 (ocean)", only the top face,
      drawn see-through (80%) in its material's own base colour, a deep blue (basecolor_const -> sRGB 11, 56, 118).
      The see-through amount and no waves are ours.
      A model drawn as another object's part lists that object in its entry's "what it draws" (.308: "<object> (as its
      part <model>)"). DK Island has a sunset sea too, IslandLevelModel69 (3Dマップ_海（夕方）), placed nowhere in the
      stage file. The sea comes from IslandModelOceanObj (DKアイランドの海, placement comment 昼 = daytime) in
      scenarios 1, 3, 5 and 7, and from IslandSunsetModelOceanObj (DKアイランドの海 (夕方) = evening) in 2, 4 and 6 -
      each brings its sea model in as its part, so the scenario picks the sea.
      A model part named Mt_Replace (or numbered, Mt_Replace3 - .310) takes the placement's own material (MaterialType + MaterialTypeSlotId through the
      stage's material preset - DK Island's cover parts on the back-mountain summit: Rock slot 2 = Rock303,
      【DKアイランド】岩02_裏山の岩, the back-mountain rock). When that
      can't be found the part is drawn plain grey, and the info box now says which and why ("Placement's material
      (Mt_Replace) not found: <object>: <type> slot <n> - not in preset <preset>" or "... = <material> - its texture
      not found") (.308).
    - Banandium chips: BananamondChipRandomPut (the placed object) has no model - the game makes a BananamondChip
      there - so the BananamondChip model (2 m across) is drawn at each one, turned by its Rotate (.299). The
      placement's Scale (4-8) isn't used on the chip - we read it as the size of the random spot - and the chip's
      middle goes to the nearest point of the ground / rock / a model within that Scale of its spot, its turn kept,
      so it sits half in it like the fossils (.301; the spot isn't on a surface in the files - our reading of the Scale). Its texture is shown as
      it is (the bananas' gold colouring isn't used on it).
    - Stand-in models: a model whose parts are all "Dummy__..." is a material holder (unticked) only when it's also
      tiny - at most 2 m across, like HillLevelModel06's 1 m cube (.299: DK Island's ship lamp, anchor and mine sign
      are single "Dummy__" parts with real textures; they were unticked / listed as a material holder).
    - MoneyRush (a gold spot that sprays gold when hit; the game shows a particle effect): a static glittering spot -
      a gold four-pointed star in three crossed planes, 2 m across - "Object: MoneyRush (glittering spot)". Shape,
      size and colour: our choice.
    - Gold veins (VoxelMoneyRail, 金脈レールの起点; the game builds the voxel part along its rail): a gold bar 1.5 m
      square along each edge of its GraphRail's control points - "Object: VoxelMoneyRail (gold vein)"
      (VoxelMoneyRailCrystal: "crystal vein", purple). The bar's size and colour: our guess.
    - Waterfalls (WaterVoxelFlow, "ボクセル水流", voxel water flow - in the underground cavern): the game sizes their
      water itself (voxel part "Flow", size assigned by its code; a cylinder, FlowRadius 4 m by default, material
      WaterVoxelMaterial03). Drawn as see-through pale blue cylinders 8 m across, from the rock above their place down
      to the ground below (the terrain, voxel objects and models - placed after all of those; nothing above: from
      their place; nothing below within 300 m: 30 m down) (.296), listed as
      "Object: WaterVoxelFlow (waterfall)". The length, direction and colour are our guesses. Water surfaces don't count
      as rock above (.313: DK Island's falls, IslandLevelWaterVoxelFlow, stopped at the sea 6 m up).
      A water-surface object (…WaterSurface…, e.g. DK Island's IslandLevelWaterSurface00, 水面00 - the pool round the gold
      platform) is drawn as water too, its untextured parts in its own "(water)" entry (.313; before, a white disc).
      Voxel water (material type Water, "Material: Water: Water001"...) is drawn the same see-through pale blue (its
      material's average colour is white; the game draws it with its water shader).
      The cavern's pool is part of the cavern model HillLevelModel03 (pCylinder21__Mt_Water00, at height -152 - the
      actor's FluidSurfaceParam says the same): it has its own entry "Object: HillLevelModel03 (water)" and is drawn
      like the puddles - a faint dark see-through film (its material lets 75% through over a near-black base). Its actor
      names a voxel material for it (Water005) with DisableTextureFitting, so that isn't used for its look (it drew
      white up to .289).
    - Voxel NPC bodies come from their pack's NpcVoxelParam VoxelShape (Happy -> VoxelBodyHappy...). A shape with a
      direction (ArrowLeft / ArrowRight / ArrowUp / ArrowDown) has no body of its own: VoxelBodyArrow, which points
      along +x in its file, is used turned - Right as it is, Left mirrored, Up / Down stood on end. Which side is the
      NPC's front (+z) is our assumption. "Random" NPCs get a shape when the game runs; the map draws the default body.
    - Stand-in models (every part named "Dummy__..."): HillLevelModel06 ("丘：天井の雲00", hill: ceiling clouds 00) is a
      1 m cube 500 m under the layer carrying the cloud material Mt_Cloud00 and its rainbow-cloud textures
      (WildLevelCommonRainbowCloud01). It's listed as "Object: HillLevelModel06 (cloud material holder)", unticked at
      first. Our reading: it brings the material into the stage for the game's own cloud drawing and is never seen.
    - GrowNpc (the tree NPC, scenarios 4 and 5) is drawn fully grown: its trunk and three branches are voxel parts
      in its actor (GrowNpcStem, and GrowNpcBranch on the model's joints BranchPoint_1 to 3), and its model - the
      shards, leaf crown and leaf clusters - is posed at the end of its GrowStem animation. (Which animation and
      joints are our reading; the result matches the game's grown tree.) The trunk and branches are listed under
      Material, the model under Objects.
    - The hole down to the layer (HillLevelModel07, high above) is drawn in the voxel material its actor names
      (MaterialFittingParam: Rock131, "all materials"). Only the parts a model marks for fitting take it (shader param
      material_id 8 - our reading; models that mark none still fit every part). The hole's two haze discs (Mt_Sky00
      above it, Mt_Sky01 below) aren't marked: they're drawn in their own pale yellow (const_color0), see-through,
      unlit. The game blends them (their render settings); how see-through is worked out by its shader as it draws,
      so the amount here (35%) is ours. Mt_Sky00 hides what's drawn after it, Mt_Sky01 doesn't, as their settings say. Glowing shop signs (materials Mt_NeonPink / Mt_NeonBlue / Mt_NeonWhite)
      take the colour their material sets (basecolor / emission constants) over their stone texture, lifted a little
      towards white for the glow (that lift is ours). CopyFooting has no colour texture: its opacity map cuts out its
      pieces, drawn silver-white with a faint lilac in the shade (our colours).
    - Object: everything else the stage places that has a model (buildings, decorations,
      breakable parts, grass clumps...): Model\<model>.<model>.bfres.zs, from the stage's object and
      placement lists, at its place, turn and size, with its textures (small copies - they're seen
      from far off). One entry per model ("Object: HillLevelDecoModel07"), grouped by the name up
      to its number; the count is how many are placed. Things placed without a model file of that
      name: the actor's own settings are tried next (Pack\Actor\<name>.pack.zs ModelArcName), then a
      voxel object (ObjectData\Voxel\<name>.alsarc.zs with its grid from Voxel\Geometry, or the
      voxel parts the actor's pack names - banana roots...). Voxel objects are placed by their own
      origin: the grid sits centred on the box in their Voxel\Geometry file (AABBMin / AABBMax) -
      checked against parts the game built into the terrain - and
      their voxels go into the Material list (Soil_Type_00 -> Material: Dirt...), so unticking Dirt
      hides dirt houses too.
    - the village houses and other voxel parts that are their own actors (IsCreateActor in the
      stage's voxel list) aren't in the terrain fields, so they're drawn this way as well. The
      stage gives many of them material "rainfall" (in its voxel list, linked to the part): the game
      drops rock, grass, mud or soil onto them when they're made - Hill's houses get a second rock over
      their roofs, banana rocks grass on their tops. The map repaints those parts the same way, from
      the game's settings (the area, what is dropped, what it may land on, spacing, size, steepest
      slope). How the area's size is read and the ray spacing (no random spread) are our guesses, and
      only the material changes - the drops add no voxels.
      Their layers (Rock_Type_00...) are named by the game's material for that slot (Rock131 on Hill):
      the stage's VoxelMaterialPreset -> VoxelMaterialNatureList, the same chain the game uses. Anything still without a model (sound / camera / effect points, NPC controllers...)
      is a small grey box under "No model", unticked at first - hover one for its name. Its pack says which kind:
      "No model: Effect only: <name>" (an Effect component and no model: light shafts, fish, mission points, money
      rush - particles in the game), "No model: Logic only: <name>" (no Effect, no model: cameras, generators,
      watchers, selectors, sound objects, CheckPointTmp's return points, TransparentWall - nothing drawn in the
      game), "No model: Not found: <name>" (its pack names a model or voxel parts we couldn't follow).
      TadoruyaNpc (タドルヤの民) is a voxel NPC with no body shape of its own (VoxelParts VoxelNpcNormal, no geometry):
      drawn with the default body, VoxelBodyDefault - our guess, as for other NPCs whose shape isn't found.
      The editor's placement guides (CommonManualPlacementSurface..., yellow cylinders) are left out.
    - Surface object: the grass, flowers and small rocks scattered over the layer (tens of
      thousands), from ClusteredRendering\StageData\<stage>\<stage>ScenarioNN.ProceduralPlacement.byml
      (each with its own position, turn and size; Emerald Rush's file is in the DLC). One entry per
      model ("Surface object: HillLevelSurfaceObj07"). If a layer has very many, the most numerous
      kinds stop at about 14 million vertices for the whole map (the info box says if some were
      left out). Unticked things aren't sent to the graphics card, so unticking grass speeds the
      view up.
      A surface object made only of stand-in parts (Mt_Replace / Mt_Fragment, no texture - DK Island's stones
      IslandLevelSurfaceObj44 / 45 and fragments 50) takes the voxel material of the ground at its spot, each one
      its own (.311). The scatter file gives no material, so that's our reading.
    - The resolution slider (as for Mario Kart World's terrain; it can be moved while the layer is loading - that load
      stops and the new one starts): low (at first) - the terrain from 2 x 2 x 2 voxels a point and a quarter of the
      surface objects' room (the most numerous kinds - the grass - are left out first; the info box says how many);
      high - the same terrain with every surface object; full - every voxel and every surface object.
    - Loading speed: the layer's arrays now grow in steps instead of to the exact size for every object (that copied
      the whole map once per grass tuft: about 3.5 minutes for Hilltop's surface objects up to .290).

SOUND PLAYER
  Click a .bwav file (music, sound effects, voice lines) or a .bars sound archive in the tree and
  click "Play" above the viewer, or right-click it (in the tree or the search results) > Play sound.
  A player window lists the sounds in the file (a .bars archive holds several, by name):
    double-click a sound to play it; Play/Restart, Stop, and a slider to jump around
    "Loop" repeats music at the game's own loop points (only sounds with loop points can loop)
    "Save as WAV..." saves the selected sound as a normal .wav file
  Like the 3D view, it reads the sound from your original game dump, so nothing extra is made at
  extraction. Handles DSP-ADPCM, PCM and Opus sounds (.369: MKW's longer music in Stream\ - the ending, staff roll,
  Jukebox outros - is Opus, decoded with libopus 1.5.2 from xiph.org, BSD licence: source\opus\COPYING_opus), mono,
  stereo and more channels (mixed to stereo).
  (.370) A BARS whose sounds hold no data at all - DKB's Voice\Resource\<language>\Addon\Demo*.bars: each BWAV stores 0
  samples, so it's only a reference to its Stream file - now opens; the sound is read from Stream\<name>.bwav(.zs) as
  for the MKW prefetch BARS. Looked for (.371): <the BARS's name>_Stream\ beside it - where DKB keeps them, e.g.
  Addon\DemoBananamondGet_Stream\Demo_BananamondGet_5Bananas_001.bwav, found by searching the dump - then a Stream folder beside the BARS, one folder up, Stream\<the BARS's folder
  name>\ one folder up, and beside it; for a file in updates\<id>\romfs\ the same places in base\romfs\ too. That
  search is OUR reading of where the game keeps them, not something the files say.
  A .bars sound that holds only its start (the rest in Stream\<name>.bwav) plays in full from that file; .368 reads
  such starts whose channels sit one after another (DKB's ambient loops, e.g. AtmosAmbArena.bars).

MSBT control tags appear as [group:type PARAMS] ... [/group:type].
The RomFS folder, last scan, recent searches, last ZIP folder and window layout are remembered
in ns2dig.ini. (.424) So is the main window's place: its position, size, monitor and whether it
was maximised (it opens centred on the main monitor if that monitor isn't connected any more).
If Windows Defender or SmartScreen flags ns2dig.exe (a false positive - small unsigned
programs often trip its machine-learning check), build it on your own PC instead: double-click
source\build.bat. It installs the Zig compiler with pip and writes a fresh ns2dig.exe here.
Before unzipping a downloaded copy, right-click the ZIP > Properties > tick "Unblock" > OK.

If the program ever crashes it says so and writes ns2dig_crash.txt next to the EXE -
send that file (it says what the program was doing and where it failed).

Command line (no GUI):  python ns2dig.py <romfs folder> <output folder>

source\ has the full C source of ns2dig.exe (alsarc_gui.c, its look in ui_theme.h / ui_main.inc / ui_skin.c, and the viewers: vox3d_*, snd_*, tex_*, lyt_*,
font_*, lgt_*, evt_*, vid_*, terrain_core.h and the other *_core.h files) plus a copy of ns2dig.py.

THIRD-PARTY CODE AND DATA (all open source; each licence is included)
  zstd              Zstandard decompression (zstd.c / zstd.h). BSD licence - source\zstd_LICENSE.
  libvpx            VP9 video decoding for the video player (source\vpx). BSD licence plus Google's patent
                    grant - source\vpx\LICENSE_libvpx and source\vpx\PATENTS_libvpx.
  texture2ddecoder  ASTC and BC texture decoders (source\t2d). MIT licence - source\t2d\LICENSE_texture2ddecoder.
  vgmstream         (.385/.392) PTADPCM decoding, Wwise layouts, and the Wwise Vorbis packet / setup rebuilding
                    with its codebook data (snd_core.h, wwvorbis_core.h). ISC licence - notice in snd_core.h.
  ww2ogg            hcs's Wwise Vorbis conversion, which vgmstream's code above was converted from; codebooks
                    from the Wwise SDK as ww2ogg extracted them. BSD-style licence - source\LICENSE_ww2ogg.txt.
  stb_vorbis        Ogg Vorbis decoding (source\stb_vorbis.c) by Sean Barrett. Public domain or MIT - at the
                    end of stb_vorbis.c.
  SPIRV-Headers     The SPIR-V instruction tables inside ns2dig.py (used to disassemble Switch 2 shaders)
                    come from the Khronos Group's SPIRV-Headers (https://github.com/KhronosGroup/SPIRV-Headers),
                    MIT-style licence - source\LICENSE_SPIRV-Headers.txt.

To build: double-click source\build.bat (the commands are in it).
  (app.rc embeds app.ico and app.manifest; make_icon.py redraws app.ico)


ABOUT
ns2dig and its demo ROM were written entirely with Claude (Anthropic) as an AI-assisted ("vibe
coded") project: every file reader, viewer, the scanner and the made-up demo game were produced by
Claude from my instructions, testing and feedback.

LEGAL NOTES (COPYRIGHT AND ANTI-CIRCUMVENTION LAW)
I am not a lawyer, and this is not legal advice. It sets out why I believe ns2dig does not breach
copyright law or anti-circumvention laws (the US DMCA, or the equivalent technological protection
measure rules in Australia's Copyright Act 1968). If you need certainty for your situation, ask a lawyer
where you live.

Why I believe this:
  1. No Nintendo code. Every file reader and viewer in ns2dig was written from scratch by working out
     how each file format is laid out, which is interoperability work. No Nintendo SDK code, headers,
     libraries or tools are included, and no Nintendo program code is copied into the app.
  2. No game content. The download contains no game files, models, textures, sounds, videos, text or
     fonts. ns2dig only reads files that the user already has.
  3. No keys and no decryption. ns2dig contains no console or game keys and cannot decrypt anything.
     It only reads a RomFS that has already been decrypted and extracted, so the app itself does not get
     around the copy protection on Switch 2 games or consoles.
  4. Open-source parts only. All third-party code and data is open source and used under its licence,
     with each licence included (see THIRD-PARTY CODE AND DATA above).

Things to be aware of:
  - Parameter names. About 300 short parameter names (for example "FogDensity") in source\aamp_names.h
    and ns2dig.py were read from the game's executable. The game files store these names only as
    hashes, so the names are needed to make lighting files readable. They are single words used as
    labels, not program code, and short names like these are generally treated as facts rather than
    creative works.
  - Font obfuscation. Switch 2 games store some fonts with a simple 4-byte XOR scramble. To display or
    export those fonts, ns2dig undoes it. This is a format step done on a file that has already been
    decrypted, not decryption of the game; whether it could ever count as a protection measure has not
    been tested in court. The fonts themselves are commercial fonts owned by their makers.
  - Making the dump. ns2dig needs a RomFS that has already been decrypted. Making one from a game
    cartridge needs the console's keys. In the US, the DMCA's exemptions generally do not cover
    individuals doing this, even for games they own. Australia has similar rules. That step is outside
    ns2dig and is the user's own responsibility.
  - What you export. Everything ns2dig shows or exports (models, textures, sounds, videos, text,
    fonts) is still owned by Nintendo or other rights holders. Looking at it for your own private study
    is very different from sharing or publishing it.
  - Sharing ns2dig. Share only the app and its source as distributed: never include game files or keys,
    and keep the licence files with it.

ns2dig is not made by, endorsed by or connected with Nintendo. "Nintendo Switch 2", "Donkey Kong
Bananza" and "Mario Kart World" are trademarks of Nintendo, used here only to say which games the app
reads.

Figures (DK Island): their plain parts (Mt_Body, Mt_Voxel, Mt_Parts...) get their look from the figure's own actor pack -
MaterialFittingParam's TargetMaterialList names a voxel material per part (FigureDangoro Mt_Body = Sand000; FigureGush
Mt_Voxel / Mt_VoxelBody / Mt_Parts = Soil073; FigureShioShio Mt_Voxel = Slug000). From the game files. If a part still
draws plain, the info box's "Voxel material for a part not found" line says which file was missing.
Waterfall columns: the search for the rock above / ground below now only counts surfaces facing the column (one of DK
Island's five falls started inside the rock at its foot and met that rock's top from inside - a short disc). Our choice.
Plain-named parts (Mt_Body, Mt_Clear...) take a voxel material only when the model marks them for it (material_id 8),
if it marks any - the figures' glasses, glow and see-through parts aren't voxel materials. From the game files.
DKB figure / object material colour: a part whose material has a basecolor_const other than white (and uses the game's
CommonObject shaders) has its colour texture multiplied by that colour - the Kong elder's banana hair and beard are white
textures with basecolor_const 1 0.57 0 (banana yellow). The colour is the game's (linear -> sRGB); its glow colour
(emissioncolor_const) is left out - our choice.
DKB neon (the cannon barrels' star emblems, Mt_Neon): its glow texture's tubes are coloured from the game's neon colour
strip (CommonObjectNeonTexture_EmmMix2, cyan -> pink -> cyan) by height, dark between them. The game scrolls the strip;
here it is still, and how the strip is laid on is our reading.
Figures' effect discs (FigureElevator / FastTraveler / SkyDivingBoss, Mt_EffectAlpha / Mt_EffectBase - no colour texture):
drawn in the material's const_color2 (light cyan, teal). The colours are the game's; that const_color2 is the colour is our
reading. Drawn solid, not see-through.
DKB figure parts with no colour texture are drawn in their material's colour (basecolor_const): Funky Kong's sunglasses
(light blue), Void's energy (blue-violet), the DK Coin figure's coin (dark gold - it's a metal; the game's shine makes it
brighter). Wrinkly Kong's see-through tail (Mt_Clear) uses const_color2 (grey-blue) like the effect discs - our reading.
All drawn solid. The colours are the game's.
Walking DK Island: IslandLevelDistantView01 (the far backdrop) is ticked while you walk and unticked again afterwards if it
was unticked before, like the sky. It isn't walked on.
Walking Ingot Isle (SL1): its backdrop GroundLevelOnOffDistantView02 to 05 (far terrain, red trees, banana mine, moon) is
ticked the same way (your choice, .331).
Walking the Lagoon (SL100): LakeLevelDistantView10 (cloud sea) and LakeLevelOnOffDistantView00 (the monkey floating
islands) are ticked the same way (your choice, .333).
Walking the Freezer (SL500s), The Divide (SL400) and the Forest (SL600s): their backdrops are ticked the same way
(your choice, .353) - IceLevelOnOffDistantView00-02, BranchLevelDistantView00 / 01, ForestLevelOnOffDistantView00, 02,
04 and 05. Not the Forest's 01 / 03 (the middle and lower levels' backdrops - their rock covers other floors, .354).
Walking the Tempest: StormLevelOnOffDistantView00 / 01 are ticked the same way (your choice, .358); their flat, wide
parts with no colour texture (00's large floor) are left out - our rule.
A model part that only casts a shadow (its material name has "Shadow" and it has no textures - the Landfill's
ArenaLevelModel00 wraps its tower in one, Mt_WallShadow) is left out - our reading (.358).
Material switches (SwitchMaterial / SwitchMaterialLarge, model MaterialSwitch / MaterialSwitchLarge): the placement names
two materials, MaterialA and MaterialB (the Racing layer's: Grass and Mud). The switch's Mt_Replace parts take MaterialA
and its Mt_Replace2 parts MaterialB, by the shapes' own names (MaterialA__Mt_Replace, MaterialB__Mt_Replace2) - the
game's; the ring of blocks round its top is half of each (.358).
Primitive boxes of one kind placed in different materials (the Racing layer's start / finish line: glass cubes,
LevelCommonParts33, Crystal slot 1 and 2 alternating - a checkerboard) get one entry per material,
"Object: <name> (<material>)"; before .359 every box took the first one's material.
The Groove (.360): soft shades (Mt_Shade - only a see-through map) are left out; lights with no textures (Mt_Light,
Mt_LightPlate, Mt_FarPlate) are a pale warm white; the record's edge (RecordPlayer Mt_RecordSide) uses the record's face
texture; the gold / rubber bars (SoundLevelPrisonGridMaterialChange...) are drawn gold (Money000) - the game switches
them, nothing in the files says which comes first. All our readings.
Walking the Feast: MeltLevelOnOffDistantView00, 01, 03 and 04 are ticked the same way (your choice, .361; not 02, the
abyss). The Feast's boiling oil (Mt_OilSurface, no colour texture) is drawn in its material's base colour, golden
yellow (the game's basecolor_const), solid.
Walking Planet Core: CoreLevelOnOffDistantView00 / 01 are ticked the same way (your choice, .362).
Walking New Donk City: CityLevelDistantView00 / 07 are ticked the same way (your choice, .362). Its CityLevelModel
entries (but 00, 09, 21) and a few demo / boss objects start ticked (your choice).
New Donk City's rising abyss (VoxelRisingAbyss, model CityLevelModel20): its haze sheet (Mt_Moya00, 16 km wide) has
texture coordinates running once across the whole sheet - its texture is repeated every 32 m instead (our guess, .362).
Smashin' Stats (.364): under Show all / Hide all, a DKB layer map lists the game's Smashin' Stats for the layer and the
scenario shown (all its sublayers) - the name the game shows, the objects that hold it (click a row: a list of them,
each with its number of copies and cubic metres; picking one flies the view to it - its biggest copy, or the nearest
when they're all the same size; "Terrain (whole layer)" frames the map) and its cubic metres, most first. The rows:
every stat the wiki (mariowiki.com, Smashin' Stats) lists for the layers, plus any other the layer holds; the empty
ones last, in the wiki's order. From the game: the names (Mals USen Glossary/Material.msbt) by each voxel material's
NameForFocus or material type, and which types can't be broken (Voxel\VoxelMaterialType: those aren't counted).
Our readings: volumes are voxels x their size (objects: as filled before overlaps, at the placement's scale);
Money and the Emerald materials count as Gold; NameForFocus UseNature (the Feast's salt rocks) = the type's name
(Stone); models that break but hold no voxels (ParameterClassName with "Break") are listed with a dash under their
placement's material, or with none under Inorganic Matter (ObjectDefault).
What objects with no voxels are made of (.372): any placed object with no voxels - broken or not, since Pauline can
target and copy it - is listed (with a dash) under what its collision is made of, from the game files: its collision
shape Phive\Shape\Dcc\<actor>.Nin_Ounce_NVN2.bphsh.zs tags each part with a collision material (an index into DKB's
PhiveConfig - Phive\Config\PhiveConfig.byml.zs - SubMaterialCollection, e.g. CollisionTree05), and Material\CollisionMaterial.alsarc.zs gives that one's
NameForFocus - the name shown when it's targeted (Glossary/Material.msbt: TreeCol = Wood, RockCol = Stone, Mushroom =
Mushroom, Metal, ClothCol = Fiber, GlassCol = Quartz, Junk = Trash ...) - or, with none, its voxel material type. So
new rows can appear (Mushroom, Metal, Fiber, Quartz, Trash, Hard Plastic, Leaf, Seed, Neptunite, Void Metal ...). A
breakable model's own placement material still comes first; one with no collision stays Inorganic Matter; objects
with no collision aren't listed. OUR reading: the shape file is the one named after the actor (the game reaches it
through the actor's PhysicsParam, which we don't follow), and what Pauline's copy then makes isn't in the files (a
mushroom's material, CollisionTree05, is labelled under trees/wood - 樹木 - but its name is Mushroom).
In a row's list (.373), such an object shows what it's made of instead of a volume: its collision material(s) with
that name, each with its internal label in English and whether it can be broken - e.g. LakeLevelDecoModel13 x29 -
CollisionTree05 "Default: trees/wood, Lagoon, mushroom" breakable. From the game: the material's name, its
Japanese label, and its voxel material type's HardnessType (Unbreakable or not). OUR translation of the labels, part
by part (the layer parts: 貯水湖 Lagoon (the Lagoon layer), 音の階層 Groove, 溶解 Feast, 氷河 Freezer, 荒野 Canyon, 原生林 Forest,
階層共通 all layers). Every object shows its copies, x1 too. List as text has a "Made of (collision)" column.
The list is at most 760 px wide (at 100% scaling) and never wider than the screen; a longer line ends in "...", and
the line under the mouse scrolls along to show the rest after 1 second (.374).
Right-click the table: List as text - the whole table, tab-delimited (material, object, copies, cubic metres; a
"(total)" line per stat), to select and copy (.365).
Not ForestLevelDistantView00-03: they're named "for shadows only" (影専用) and aren't seen in the game.
The Freezer's abyss (IceLevelOnOffDistantView00's Mt_Abyss00, a large flat floor with no colour texture) is its own
entry, "Object: ... (abyss)", unticked and not ticked for walking; drawn cloudy lavender (our colour, .356).
Walking the Canyon (SL300s): WildLevelDistantView08 / 11 are ticked the same way. Each Canyon floor has its own cloud sea in its own backdrop (the game switches them per floor):
WildLevelOnOffDistantView00's Mt_Black00 at -40 and 01's Mt_Black at -238 - split off as "Object: ... (cloud sea)",
unticked and not ticked for walking (.358: the -40 one covered the floors below). The Canyon sky's texture
(WildLevelSkySunset01_Hdr) is near-black below the horizon glow - the game hides it with clouds and fog; that part is
filled with the colour just above it, dimmed - a red-brown floor, our colours (.358). The Tempest sky's texture
(StormLevelSky00Sky00_Hdr) is flat white below the horizon - drawn dark purple storm cloud there instead, our colour (.359). The
Canyon's Mt_Black parts have no colour texture (the game colours them with its fog); drawn dusky red through the shared
cloud mask - our colours, from your screenshot. The Canyon's ceiling clouds (WildLevelDistantView08) have a rainbow
colour texture (WildLevelCommonRainbowCloud01_Alb) that the game recolours in its shader; drawn by their opacity map
between a dusky red and orange-brown - our colours (.357). The Divide's black sky (LevelCommonSkyBlack00) is drawn a
plain blue-teal like its cloud floor, unlit - our colour (.356 / .357).
A sky's parts with no colour texture of their own (the Resort sky's sun glow, ResortLevelSky00Sun00 / Sun01 - the
game blends them in softly; drawn solid they were a giant grey disc) are left out - our choice (.357).
Fruit (FruitSmall / FruitMedium / FruitLarge - strawberry, orange, pear): the whole fruit is drawn from its voxel body
(the pack's VoxelPartsMap FruitDefault) in the voxels' own materials, as the placements say (UseMaterialFromVoxelBinary);
the pieces it breaks into aren't drawn. The model's parts with no colour texture are left out - our reading (.357).
The fruit's stem (FruitSwitch; the watermelon's FruitSwitchExtraLarge - a sub-actor that takes the fruit's place) is
drawn on the fruit's top - the fruit stands on its place, its geometry box running from 0 up (.359; at the place itself
it was under the ground) - our reading. The giant watermelon (FruitExtraLarge) names its whole fruit "Default", not
"FruitDefault"; for any Fruit actor the first part that isn't a break-apart piece is used (.358).
A model part with no colour texture but a glow texture (the Forest backdrop's canopy-sky, Mt_FarCeiling00) is drawn
from its glow texture, brightened; a far ring with no textures at all (Mt_FarAround02) is left out - our reading.
Ingot Isle's backdrop colours (.331): the far red trees (GroundLevelOnOffDistantView03, Mt_Leaves) are their grey leaf
texture times the material's red (basecolor_const 0.39 0.05 0.05 - the game's), cut out by their opacity map; the far
sea (DistantView02's Mt_Sea00, no colour texture - the game reflects the sky in it) is a deep night blue-purple (our
colour); the fall-out floor (Mt_FallOutField) is its cloud pattern between its own two dark purples (the game's).
Talking NPCs placed several times in one spot, one per point in the story (DK Island's Void: the sad Void for Level1,
Void for Level2 and Level4, two of them turned round): only the latest is drawn - the highest Level number in its
EventFileParamPath (here Level4, facing north). The game shows one at a time; which one we keep is our choice.
Zip lines (DKB, ZipLine): each top post links its other end in the stage file (Links / Point, "next point"). The game
draws the cable in its code - the model is only the post, with a bone LinePoint 7.92 m up where the cable meets it. The
map draws a straight dark-grey cable 0.15 m thick from LinePoint to LinePoint, as its own entry "Object: ZipLine
(cable)". The ends are the game's; the straight line, thickness and colour are our choice.
The neon colouring (cannon barrels) is now only for neon parts (Mt_Neon); the zip line posts share the neon strip and
had their own colour texture replaced by it in .315 / .316.
Live voxel NPCs' eyes (Npc2VoxelTalker... and other Npc2Voxel NPCs): the game adds them as a sub-actor (the pack's
SubActorParam: VoxelNPCEyeCenter, "both eyes") at the body's bone EyeCenter_<body shape> in the VoxelNPC skeleton
(Default: 3.71 m up, 1.04 m forward). Drawn there as their own entry "Object: <NPC> (eyes)", with the default eyelids
(Eyelid00; the file's other three sets are other expressions). The eye sockets and lids take VoxelNPC000, the voxel NPC
material the figures name for theirs (our reading for the live NPCs). The legs sub-actor isn't drawn.
Textures the model's material clamps instead of repeating (its sampler's wrap mode, from the file): drawn clamped. The
figures' eyes (FigureChunkyKong's Mt_Eye: its texture coordinates run -0.8 to 2.4 across the eye, so repeated they showed
4 pupils per eye; clamped, one pupil and the eye's white around it).
NPC faces with one shape per expression in the file (Rambi: Pg_Eye / Pg_EyeClose / Pg_EyeHalfClose / Pg_EyeSmile; Dixie
Kong: Eyelid_Fullopen / Close / Halfopen / Anger / Sad, and the PursedMouth head): the game shows one, the map drew them
all. Only the open eyes are drawn now (Pg_Eye, Eyelid_Fullopen, the default head) - which expression is our choice.
Talking NPCs whose pack names an animation project (ModelParam AnimArc3, e.g. Void: ".../VoidNPC/workspace") are drawn
in the first frame of its idle clip (Model\VoidNPC.anim.bfres.zs, WaitVoidNPC) instead of the model's own pose. Void's
eyelids are skinned to eyelid bones and shut in the model's own pose; in the idle clip they're open. The clip and frame
are our choice.
LifeVoxelItemRegenerate (the fruit you eat down to its core): the model is only the core and a cage; the fruit itself is
voxels the pack adds (VoxelParts Body: LifeVoxelItemRegenerateVoxel, its look UnitMaterialParam "Outer" = Melon000). It's
drawn whole, at the model's origin (its own coordinates, 0-7.4 m up, fit the core's two ends - our reading). The cage
decoration is in the model six times, one per cage material; only the placement-material one (Pg_Cage) is drawn now.
Opacity maps that are mostly in-between values (see-through glass rather than a cut-out shape - IslandLevelModel12's
Mt_GlassVoidHouseEmeraldBox01, the purple disc at 0, 12.1, 640.1) are drawn solid: cutting them at half made a jagged ring
of holes. Over 40% of the map between 30 and 225 counts as glass - our rule; the map doesn't blend models.
DK Island's scenarios are named too (the game's labels, RSDB Stage table, in our English): 1 day (the default), 2 sunset,
3 day, Emerald Rush, 4 sunset, Emerald Rush, 5 flashback, 6 the NUP ending (NUP is the game's own abbreviation), 7 the
fight with the Void. They weren't matched before (the island uses a short form, エメラッシュ, and other words).
Sub-actors that move with their object (the pack's SubActorParam, IsSyncMovement - Void's rocket-banana pod,
Npc2KongTalkerVoidPod, model VoidPod) are drawn at the object's place, as their own entry. That it sits exactly at the
object's place is our reading (the pod's own animation, VoidPodNPC, isn't applied).
Single model view: clamped textures are clamped there too (the figures' eyes - one pupil). In the bind pose ("Bind pose
(no animation)") a face with one shape per expression (Rambi, Dixie Kong) shows only the open eyes; with an animation
playing, its own visibility tracks decide which shows, as before.
Single model view, bind pose: a model whose eyelids are moved by bones (Void: Eyelid_Upper / Lower) has them opened - just
those bones, from the first frame of the open animation file's Wait clip; the rest stays in the bind pose. Our choice of
clip and frame (checked: Void.anim's Wait and VoidNPC.anim's WaitVoidNPC both open them).
Before / after pairs: an object that appears when a switch turns on (Links SwitchAppear / SwitchSaveAppear), in the
same spot as one the switch removes (SwitchKill / SwitchSaveKill), is left out - the layer as it starts has the second.
Hilltop's banana rock: the Void-covered HillLevelModel05 is drawn, not the plain bedrock HillLevelModel04 that replaces
it later (and a voxel NPC's happy shape, Npc2VoxelTalkerHappy, for its random one). Objects that only appear later
with nothing in their place (DK Island's zip lines, Void, Rambi) are still drawn.
Void-covered terrain: a Void peg (VoidMaterialObj) links "void-ify area parts" (Links VoidMaterialAreaParts -
Hilltop's LevelCommonParts34-38, 84 of them, IsCreateActor false). They are volumes, not drawn themselves: the
terrain inside them is drawn in the game's Void material, Void000 (Voxel\VoxelMaterial\Void000.vmat.zs, texture
Void000_Alb - the purple circles), listed as "Material: Void: Void000". The game makes this swap in its code until the
peg is freed. Our reading: every voxel-material corner of the terrain inside one of the part's solid voxels, or within
1 voxel of one, takes Void000 (the margin is ours).
Lighting switches: GraphicsEnvChangeObj and DemoGraphicsEnvChangeObj (グラフィックス環境書き換えオブジェ - they change
the lighting) are listed as "No model: Logic only" and not drawn. The model their pack names is an editor marker
(an untextured prism at Ingot Isle's 0, 0, 0) - our reading.
Clear crystal: a model part whose material bends light through it with a tint (transparent_eta above 0 and a
transparent_color that is a pale tint, not white - Debrischan's shell, Outer__Mt_BodyOpc; untinted glass such as DK Island's pool
under Void keeps its own texture) is drawn see-through in its transparent_color (pale lavender), 75% let through - the amount is our
choice (the game works it out as it draws). Its colour texture's patch for it is black, which drew a black ball.
The crystal's inner face (Inner__Mt_Body, just inside it) isn't drawn - solid, it hid the gold lump (our choice).
Carried voxel lumps: an enemy whose pack has a VoxelPartsMap FragmentBody (Debrischan's gold lump, 体内破片) gets
those voxels inside it, centred on the model's Voxel_Attach joint, in the material its placement names
(MaterialParameterName MatName_Type - MoneyCheap on Ingot Isle, through the layer's preset). The RewardFragment
(the piece left after it's beaten) isn't drawn.
Placed Banandium chips (BananamondChip with PlacementType OnVoxel / InVoxel - Ingot Isle's): their point is the chip's
middle, not its edge, and like the random ones each is moved onto the nearest surface within 3 m, so it sits half in
it - our reading. Not moved if nothing is that close. InAir chips float in the game and are left where they're placed.
Waterfalls run from the ground below to the rock above, passing through any chips in the water (Hilltop's).
Placeholder material (Dummy000): a voxel part's Dummy layer is a placeholder the game fills from the placement. The
actor's pack (VoxelPartsParam: IsOverwriteMaterialByPlacement, MaterialParameterName) says which placement setting -
MaterialType, or MatName_Type (Zain: Rock), with its slot from "<setting>SlotId". Every Dummy layer of a placed part
takes that material through the layer's preset; a model part that takes the placement's material (Mt_Replace / Mt_Body)
uses the same setting when MaterialType isn't given. Left as Dummy only when the placement names nothing.
On / off voxel grids: a voxel part whose layer holds only the values 0 and 127 (SL10's UnderLevelKeyMoveParts00-04,
VolumeType Sdf - plain boxes) is read as filled (0) / empty (127); read as distances it sat exactly on the surface and
nothing was drawn. Our reading of the format.
Battle barriers (BarrierWall..., e.g. BarrierWallZain - put up by a switch when the fight starts): unticked at first.
Objects whose ModelName in the stage file is Japanese text (SL10's one-way doors, DoorOneWay...) are listed by their
ObjectName instead.
Pause-screen 3D map floor partitions (a DisplayName with "3Dマップ" and "仕切り" - SL100's LakeLevelModel51 / 63 / 117):
unticked at first. (Other "3D map" models, like LakeLevelModel116's rust, stay ticked.) (.375) Also unticked at first, by name: the Freezer's
IceLevelModel49 / 50 / 51 (its floors as the map screen shows them - not seen while playing) and the Forest's
ForestLevelModel51 (a small cube inside a barrel you blast out of - a trigger or switch, by the look of it) - your
information.
(.375) More untextured objects, from their models (user's info boxes): a glowing banana with only a glow texture (Desert
and Fort surface objects DesertLevelSurfaceObj13 / 14, FortLevelSurfaceObj02 / 03) is drawn with that glow texture; the
Lagoon's LakeLevelPuddleParts000-004 (Mt_Dummy, only the puddles' water textures) are drawn as puddles; a stand-in with
no textures at all (RaceLevelModel22, Dummy__Mt_Dummy) is a material holder whatever its size; Hikariski's weak spot
(Mt_Replace) uses the game's HikariskiWeak000 voxel material; the Fort's voided ostrich faces (FortLevelVoidModel06)
use Void000; Planet Core's CoreLevelBlowBreakParts02 body uses Rock238, the one voxel material its pack names. OUR
readings, from the names and textures. The Dangoro enemy (Body / Foot Mt_Replace) is covered in the material
its placement names in MatName_Type (.376 - from the game; .375 used the ground under it, which was wrong): Sand in the
Canyon (its red dirt), Snow in the Freezer, Sand / Rock / Thorn in the Forest, Salt in the Feast. Any actor with
MatName_Type on its placement now uses it for its Mt_Replace parts. New Donk City's K. Rool screens (NDCKRoolDisplay00-06,
Mt_TestMov) show their picture, CityLevelSignAnimKRool0000_Mov (one frame of the sign). Surface objects that take a voxel
material (Mt_Replace / Mt_Fragment parts) now use the one the surface placement file gives each of them
(ReferencedMaterialIndex into its ReferencedMaterials - the Feast's gold nuggets CommonSurfaceObj04 / 05 are Money000),
and the ground's under them only where the file gives none. Painted models (.376; .382: only Mt_Paint... / Mt_OilPaint... materials - others keep masks and wind weights in their
vertex colours, e.g. IslandLevelDecoModel117's wood a red mask, HillLevelSurfaceObj00's flowers wind weights): a painted part gets its paint from the model's vertex colours (_c0) times its texture - the
Feast's Ferris wheel (FerrisWheel) and gondolas (MeltLevelGondola00) gold and dark red, the merry-go-round
(MeltLevelModel04) red and white, MeltLevelModel05 dark green and white; their steel textures are grey. From the game's
files; the colours are taken as linear and shown as sRGB (our reading). Voxel-fitted parts (Mt_Cheese00 ...) are left
unpainted. Vertex colours that are almost all black are not taken as paint, and the bananas (Bananamond...) are
never painted - their gold comes from their colour texture (.381; .376-.380 drew them black). The Feast gondolas' lit trim (MeltLevelGondola00's Mt_NeonRock00, the LevelCommonLightStone00 stone texture) is
coloured by its glow colour, emissioncolor_const 0 0.8 0.8 (cyan, from the game; .379 - before, only neon whose base and
glow colours were the same was coloured). All the Feast's oil pools (MeltLevelOilSurface00-06 - 01-06 name their material Mt_Oil) are
drawn in the oil's golden colour, F4C43F (basecolor_const 0.91 0.55 0.05). Any DKB SilverStar part whose material colour
(basecolor_const) is strongly coloured multiplies its texture by it (.379 - MeltLevelCounter's red tongue, orange parts),
and neon lit from the Feast's colour table MeltLevelCommonNeonTube00_EmmMix (128 x 128: five gradient rows, then
rainbow bands) - the merry-go-round's ring Neon00__Mt_NeonTube00, the counter's Mt_Neon00 - is its glow texture coloured
by the table's first row (pink -> cyan -> pink) across it: the game's 3 lit bands. Which row and direction are our
reading, from your screenshot. The Feast's attraction counters (MeltLevelCounter) take their colour
from the model's animation file, Model\MeltLevelCounter.anim.bfres (.380): its material animations set each part's
basecolor_const - WaitCarousel red, WaitSwingAthletic green, WaitOilRiver blue, WaitMinecartBoss purple, WaitBurgerTower
orange - chosen by each placement's AttractionType (0-4; which number is which is read from the placements' own switch
comments - merry-go-round, swing, oily river, minecart boss; 4 the one left). From the game's files. Cut-out parts (a texture with an opacity map) are drawn pulled slightly towards you, so
decals lying flat on another surface stay on top instead of flickering - e.g. the merry-go-round's white zigzag trim and
logos (GizaGiza1__Mt_Scratch, MeltLevelCommonLogoSet00) on its red paint. Our drawing choice; the game blends them. A model or sub-model that is only a water sheet (SL100's LakeLevelModel52) is unticked at first - the layer's own water is there. Voxel-only actors (CrystalA: voxel parts, no model of its own - its model file only holds materials): their voxels
are drawn, not the holder cube.
The elder's stone statue (StoneStatue - its pack names no model): that layer's elder (.377, your information) with
his own textures, as the game shows him - Elder Kong in the Lagoon, Elder Zebra in the Freezer, Elder Ostrich in the
Forest, Elder Elephant in the Tempest, Elder Snake in Radiance (Model\Elder<X>.Elder<X>.bfres.zs). Their banana hair, beards, tusks (Elder Elephant) and scarf / wings (Elder
Ostrich) are white textures times the material's colour, basecolor_const 0.307 0.137 0.018 (an orange-brown once shown
on screen; the game's lighting does the rest). The elders' banana hair and beards (Mt_HairMain / Mt_Hair / Mt_Hige,
white textures) are their textures times the material's colour, as on the figures - the game's colour (an orange-
brown, 0.31 0.14 0.02, brighter in the game's own lighting). A Mt_Replace part with no material from its placement (BossMimichi's arms)
takes the first material of the actor's own voxel body - our reading.
A model's material fitting is shared by every object on the layer that uses that model (SL100: LakeLevelModel38, the
containers behind the elder, has none of its own; LakeLevelModel116, the same model, fits its Mt_Grass01 - the yellow
moss dripping down them - to Grass021). A part its own pack doesn't fit takes that one, over the layer's default
material for it - our reading.
Long part names (.336): a part whose shape name is long (over 63 letters - LakeLevelModel38's
"...GreenContainer016__Mt_Grass01") keeps its material name whole; it was cut off, so material rules (fitting,
Mt_Replace, water, hair...) didn't reach those parts. The shape part of the name is shortened instead.
Cracks that appear as something breaks (Mt_Break parts with no texture - KeyStand's): the game shows none until the key
is turned. They fill gaps in the body, so they're drawn as the body round them (each point takes the nearest body
point's place on the body's texture) - our choice.
Void-covered models with nothing placed with them (a Mt_Void part, e.g. SL10's void-covered barrel cannon
CannonBarrelVoid): drawn in the game's Void material, Void000 - our reading.
Conveyors: a conveyor's voxel parts (VoxelConveyorMapParts - Ingot Isle's GroundLevelConveyorParts00, the gravel) are
drawn standing still, one copy every PartsInterval (10 m) from the placement toward its next key (Links KeyMoveNext),
filling the run. The game moves them, adds new ones at one end and takes them in at the other; showing the belt as if
full is our reading.

SOUNDS AN ACTOR PLAYS (.383)
Right-click a creature or object in a DKB layer's 3D view, or an actor's pack (Pack\Actor\<X>.pack.zs, or anything inside
it) or its model (Model\<X>.<X>.bfres.zs) in the tree, and choose "Sounds it plays". The chain is the game's own: the
pack's audio file (Component/Audio/<X>.al__Actor__AudioParam.bgyml) names its sound user, SeUserName (when it isn't set
there, its "$parent" file's is used); the newest Sound\ResourceListPack\BarslistPack.Product.<n>.byml lists the .bars
files that user loads; those are in Sound\Resource\ (updates first, then base). E.g. Kritter: SeUserName Kritter ->
Sound\Resource\Kritter.bars.zs (Ev_KritterAttack01 ...). Each .bars file can be opened in the sound player from there,
or the list copied with its full paths. Pauline's shout about it (Sound\PaulineShoutVoiceParam.alsarc.zs, EnmCore<user>)
is named when there is one. A model is taken to belong to the actor of the same name (our reading - most do).
