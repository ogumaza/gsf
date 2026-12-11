# gsf

gsf rips the music of Game Boy Advance games to GSF, the PSF-family format for Game Boy Advance music. A GSF set
contains the game's cartridge image, cut down to the code and data that its music reads, and a small stub that starts
one song. A player emulates the console and runs the game's sound driver, so the music plays as it does in the game.

`gsfrip` finds a game's sound driver, writes the stub for it and rips the set. gsf has no player of its own. The GSF
players built on mGBA play the sets.

## Supported drivers

`gsfrip` rips games with these sound drivers:

- AlphaDream's driver: Mario & Luigi: Superstar Saga and two Hamtaro games (Tottoko Hamtaro 4: Nijiiro Daikoushin
  Dechu and Tottoko Hamtaro: Hamu-Hamu Sports)
- Brownie Brown's driver: Sword of Mana, the US release, and Magical Vacation. Each sound that uses the music's
  channels is a song. With `--effects`, Sword of Mana's other sounds, its sound effects, are ripped too. Magical
  Vacation's sound effects aren't ripped.
- Engine Software's driver: The Santa Clause 3: The Escape Clause, the US release. Each song of the game's bank is a
  song, and it starts as the game starts it: the music volume rises from 0 to 210 of 256 over its first 53 frames, and
  song 6 starts at that volume at once. A level song starts as a level of the game starts it in a play from the boot.
  Another play can start a level song with its fade-in one step of 4/256 ahead or behind. The game's first music after
  power-on, song 10 at the title, starts with one frame at full scale (a click of 16.7 ms) from a fault of the driver,
  and the set's song 10 starts with it too. The game clicks only once a power-on: a later start of song 10 plays that
  frame silent. The set's library has the tag `_power_on`, the address of a word in the set's code, and a player that
  reads it can clear that word for a play after the first. Players that don't read the tag start the console afresh at
  every play, and song 10 then clicks at every play. Song 5 is a jingle that plays once. Song 6 plays once too: the game moves
  on before it loops. The sound effects play samples without a sequence and aren't ripped.
- Frontline Studios' MOD player, the older player of the F U H Sound System: Hardcore Pool, the European release, and
  Garfield: The Search for Pooky and Games Explosion!, the US releases, and revision 2 of Garfield's European release.
  Each part of a module that the game starts at an order is a song, with the fade-in that the game starts it with. The
  parts that no start of the game reaches follow as songs too, titled "(Unused)": three in Games Explosion!.
  Garfield's songs are numbered through its two modules. The sound effects play samples without a
  sequence and aren't ripped.
- Frontline Studios' XM-like player, the newer player of the F U H Sound System: Chicken Shoot, the European release,
  and Chicken Shoot 2, the US release. The title's music and each order list of the game's levels are songs, five in
  each game, at the master volumes that the games set on a new save. The sound effects aren't ripped.
- ITE Media's driver: Hugo: The Evil Mirror, the US release. Each song of the game's bank is a song, and it plays at
  the music volume that the game sets for it. A song that ends plays out to its last sound. In the game, the
  interrupted music comes back after a jingle's last row and cuts the jingle short. The audio of the game's videos
  isn't ripped.
- Konami's driver: Yu-Gi-Oh! Duel Monsters Expert 2006, the Japanese release; Yu-Gi-Oh! World Championship
  Tournament 2004, the European release; Yu-Gi-Oh! 7 Trials to Glory: World Championship Tournament 2005, Yu-Gi-Oh!
  GX: Duel Academy and Rave Master: Special Attack Force, the US releases; Hunter X Hunter: Minna Tomodachi
  Daisakusen!!; Hikaru no Go 2; Tennis no Ouji-sama 2003: Passion Red, Tennis no Ouji-sama: Aim at the Victory! and
  Tennis no Ouji-sama 2004: Glorious Gold and Stylish Silver; and Mermaid Melody Pichi Pichi Pitch and Mermaid Melody
  Pichi Pichitto Live Start!. Each song of the song table is a song. The Mermaid Melody games play in mono, as they
  start with no save.
- Logik State's driver, GBAModPlay: Aero the Acro-Bat: Rascal Rival Revenge, the European and US releases; Zapper, the
  US release; and Pinball Challenge Deluxe, the European release. In Aero and Zapper, each of the game's modules is a
  song, and the songs are numbered in the order of the modules in the image. Aero's set adds the part of one module that
  the game skips. Pinball Challenge Deluxe starts its pieces at orders within its modules, and each piece is a song. A
  jingle ends where the game would go back to the music that it interrupted. The songs play at the music's volume that
  the game starts with.
- Nintendo R&D1's driver: WarioWare, Inc.: Mega Microgame$! and Rhythm Tengoku. Each entry of the song table that
  contains a song is a song, sound effects included. A song plays as the song table starts it. The games' stages can
  play it at another tempo, pitch or volume, or with some tracks silent, and the sets don't follow them.
- Nintendo R&D2's driver: Super Mario Advance 2, 3 and 4 and The Legend of Zelda: A Link to the Past & Four Swords, the
  US releases. Each sequence of the music is a song. A sequence that the game plays by a music number plays as the first
  such number sets it up: with its voices, its volume and its muted tracks. In Super Mario Advance 2, the tracks that
  play only while Mario rides Yoshi stay silent. With `--effects`, A Link to the Past's sound effects are ripped too,
  each on the player that the game plays it on. The game never plays the second sequence of sound effects, or three
  tracks of the first, so their titles say "Unused" and they come last. A few of the unused ones play samples from
  outside the cartridge, which no set can contain, and aren't ripped. The Super Mario Advance games' sound effects
  aren't ripped.
- Quintet's driver: Super Robot Taisen A, D, R and J; Bouken Yuuki Plaston GP, Bouken Yuuki Densetsu Plaston Gate and
  Bouken Yuuki PlaStar World: Densetsu no Plust Gate EX; Legend of Dynamic: Goushouden; Blender Bros.; Doubutsu no
  Shima no Chobi Gurumi; Gachasute! Dyna Device Red and Blue; Robopon 2: Ring Version and Cross Version; and Magical
  Fengshen. The songs of each music file are songs, numbered one file after another. With `--effects`, the sound
  effects of the four Super Robot Taisen games are ripped too, started through the game's routine for them. The other
  games' sound effects aren't ripped.
- Shin'en's GAX Sound Engine: Crash Bandicoot 2: N-Tranced, Jazz Jackrabbit, Crash Bandicoot Purple: Ripto's Rampage,
  Crash Nitro Kart, Rayman Raving Rabbids, Crash Bandicoot: The Huge Adventure and Ice Age, the US releases. Each song
  of the copy of the library that the game calls is a song, numbered in the order of the songs' headers in the image.
  The title and the artist come from the song's text. A song starts as the game's code starts it: at the game's mixing
  rate, with its set of sound effects, and at the level of the music's channels that the game sets after the start. In
  Crash Bandicoot Purple and Crash Nitro Kart, the music's volume rises from 0 to full over the first 16 frames, and
  in Ice Age over the first 33, as the games raise it after each start. Jazz Jackrabbit's level songs play at the
  mixing rate of the levels, and Ice Age plays every song at 15769 Hz. Crash Bandicoot 2 and Crash Bandicoot: The Huge
  Adventure fade from one song to the next when they change songs. Their sets start each song as the game starts its
  first song after power-on, without the fade. The sound effects aren't ripped.
- Webfoot Technologies' driver: Dragon Ball Z: The Legacy of Goku, The Legacy of Goku II and Buu's Fury, and the
  cartridge with both Dragon Ball Z: Buu's Fury and Dragon Ball GT: Transformation, the US releases. Each song of a song
  table is a song, and it plays at the music volume that the game starts with: 4 of 8, and 3 in GT Transformation. GT
  Transformation halves its music volume on one screen, and the set doesn't follow it. The sound effects play samples
  without a sequence and aren't ripped.
- am3's movie player: the movies of Kingdom Hearts: Chain of Memories, its US, European and Japanese releases. The
  sound of each movie is a song, numbered as the game numbers its movies, 1 to 5. A song starts as the game's movie
  mode starts the movie, with no key to skip it, and its sound starts about 0.1 s in, after the movie's open. The game's
  music is MP2K's (below).
- The stream player of Kingdom Hearts: Chain of Memories: its ending song, in the US, European and Japanese releases.
  The US and European releases contain the English version of the song, and the Japanese release the Japanese one. Rip
  one of the first two and the Japanese release to get both. The European release plays the same song in each of its
  five languages. The song is one stream of mono samples at 21,024 Hz, and the game's code decodes it from the
  cartridge. The song starts as the staff roll starts it and stops where the game stops it, after 4:59.544 in the US
  release, 4:59.577 in the European one and 5:00.013 in the Japanese one. The stream goes on for about 2 s after that,
  and neither the game nor the set plays the rest. "Known gaps" below covers the last 5 s of the song.
- The NES emulator of the Classic NES Series: The Legend of Zelda and Zelda II: The Adventure of Link, the US releases,
  and the Japanese games of the Famicom Mini series, Zelda no Densetsu 1 and Link no Bouken. The cartridge contains a
  NES game and an emulator that plays it. Link no Bouken is the game of the Famicom Disk System: its cartridge contains
  the disk and the Disk System's BIOS, and recordings that play in place of the Disk System's sound channel. The set
  runs the same emulator, and the sound code of the NES game plays one song with nothing else of the game. Each sound
  that the game's sound code plays as a list of notes is a song: the music and the short tunes. A tune plays alone, like
  an effect. With `--effects`, the samples, the noise and the tones without such a list are ripped too. Zelda II's sound
  code plays other music in the towns, the palaces, the Great Palace and the ending, and the set has the songs of each.
  In Link no Bouken the music of each place is in a file of the disk, and the song loads the file first. The Legend of
  Zelda's emulator sometimes takes longer than a frame, in most runs about once in 1,500 frames. The music then stands
  still for 1/60 s, in the game and in the set, but not at the same points. In mGBA 0.11.0, the sets of Zelda II lose no
  frame. The game loses none either, but for three while the ending of Link no Bouken loads its screen. Where two notes
  sound together, their phases differ from one start of a song to the next, in the game too. In mGBA 0.11.0, two starts
  of the overworld's music of The Legend of Zelda in the US release differ by 0.1 dB in the median stretch of 50 ms and
  by up to 7 dB in a few of them, and the set differs from the game by about as much. Two starts of Zelda II's title
  music in the US release differ by more than 3 dB in 45 to 82 of 1,898 stretches, and the set differs from the game by
  that much in 46 to 86. The start of Link no Bouken's title music plays on the Disk System's sound channel alone, and
  its first recording starts 10 ms later in the set than in the game.
- MP2K, the sound driver of Nintendo's SDK, which most GBA games use. Each entry of the song table is a song, and it
  plays as the driver starts it. Where a game's code sets a song up before it starts it, with another number of
  channels, a reverb or a volume, the set does the same. Golden Sun: The Lost Age has Camelot's version of the driver
  and plays each song through Camelot's sound module, as the game does. gsf doesn't rip the other games with Camelot's
  version, such as Mario Tennis: Power Tour. `gsfrip` names the reason.

The Legend of Zelda: A Link to the Past & Four Swords has two drivers: Nintendo R&D2's plays A Link to the Past, and
MP2K plays the menus and Four Swords. `gsfrip` rips a set for each. The cartridge with Buu's Fury and GT Transformation
contains three programs, the menu and the two games, each with a copy of Webfoot Technologies' driver and a song table.
`gsfrip` rips a set for each: `Menu`, `Buu's Fury` and `GT Transformation`. Their songs are numbered through the three
song tables, as `--list` shows: the menu has song 0, Buu's Fury songs 1 to 53 and GT Transformation songs 54 to 78.
Kingdom Hearts: Chain of Memories plays its music on MP2K, its movies' sound on am3's movie player and its ending song
on its stream player. `gsfrip` rips a set for each: `Music`, `Movies` and `Ending`.

A game with another driver gets "no sound driver that gsf rips found".

## Ripping a game

```
gsfrip game.gba
```

`gsfrip` writes the set to a folder next to the image, named after it with `_gsf` added. `-o DIR` writes it to DIR
instead. The set is:

- one `.gsflib` with the game's image and the stub, named after the cartridge's product code: `AGB-`, the game code
  from the cartridge's header, and the region that the code's last letter gives, such as `EUR`
- one `.minigsf` for each song, named after its place in the set and its number, such as `02 Song 1.minigsf`. The set
  lists the songs by number.
- `!playlist.m3u`, which lists the minis in order

With `--effects`, the set contains the game's sound effects too, for the games above whose sound effects `gsfrip` can
start. They follow the music, as `Effect N` with the number that `--list` gives, and the stub starts each one as the
game's code does. A sound effect plays alone, with no music under it. Most play once and end, so their length is their
end and a fade of 1 s. The few that loop get two passes and a fade of 7 s. In the game, the code stops them.

A game with a driver for each part, such as A Link to the Past & Four Swords, gets a folder for each part's set inside
that folder, named after the part: `A Link to the Past` and `Four Swords`. Each contains a set as above, with a library
of its own.

The stub takes the place of the game's start-up code. The cartridge's first word branches to it. It goes after the end
of the game's image. In an image that fills the cartridge's 32 MiB, it goes in the padding at the end, or else in the
image's longest run of zeros or of 0xFF bytes. It sets up the stacks and an interrupt handler, makes the calls that the
game's start-up code makes to set up the sound driver, and starts the song whose number the mini stores. It then runs
the driver as the game does: the routines that the game's interrupt handler calls, and those that its main loop calls
after each vertical blank. With Webfoot Technologies' driver, the stub installs the game's interrupt handler instead of
writing one: the driver's handler returns through registers that only the game's handler sets, and lets the next
interrupt in while it mixes. With the Classic NES Series, the stub runs the start-up code of the game and the whole
emulator. Once the game's loader has unpacked the NES game, the stub writes over a few places of it in memory: they
start the song, and call the NES game's sound code once a frame in place of the game. In a game of the Disk System, the
places are on the copy of the disk, and the song's files come from the disk through the BIOS first. Each mini contains
the song's number: two bytes at 0x080000BE, in the reserved bytes at the end of the cartridge's header.

The length of each song comes from its commands, as agblib's conversions read them: two passes of the loop, to the
millisecond, and a fade of 7 s, or the end of the song, to the millisecond, and a fade of 1 s for its last notes to die
away. A song that makes no sound, with no notes or only notes at a level of 0, gets no mini. In the Classic NES Series,
the NES game's sound code runs until its state repeats or the song ends, one frame after another. The length has no time
for the frames that the emulator loses.

Each song then plays on a model of the console that runs the game's sound driver. The run records every byte of the
cartridge that the song reads. It lasts for the length and fade of the song, half the length more for a song that
loops, and a margin of 10 s. The library keeps only the bytes that some song read, the cartridge's header and the stub.
The other bytes are zeros, which compress to almost nothing. Some drivers keep more:

- Nintendo R&D1's driver: the whole of each sample, instrument record and sample header that a song read part of, and
  all of the driver's code.
- Quintet's driver, whose sound DMA reads each sample from the cartridge: the whole of each sample that a song starts.
- MP2K: all of the driver's code.
- Brownie Brown's and Konami's drivers: the whole of each sample that a song read part of, and all of the driver's code.
- Webfoot Technologies' driver: the whole of each sample that a song read part of, with its entry in the sample table,
  the driver's code and tables, and the game's interrupt handler.
- Shin'en's GAX Sound Engine: the whole of each wave that a song read part of, and the library's code.
- Engine Software's driver: the whole of each instrument that a song read part of, with its samples, the driver's code
  and its tables of the vibrato's wave and of the pitches.
- Frontline Studios' MOD player: the whole of each sample that a song read part of, with its instrument's records, and
  the whole table of periods.
- Frontline Studios' XM-like player: the whole of each instrument that a song read part of, the player's code and its
  tables of periods, steps and waves.
- The stream player of Kingdom Hearts: Chain of Memories: the player's code, the whole stream and the rate table.
- The Classic NES Series: the whole of the game, without the padding after it. For Link no Bouken, that includes all
  the recordings of the Disk System's sound channel.

The model runs no interrupts, timers or sound DMA between the driver's calls, and its PSG channels never stop on
their own. On the console, those can come in another order and make the driver read bytes that the model's runs
don't. That's why the library keeps whole samples and whole stretches of code for the drivers above. `--no-trim` keeps
the whole image if a trimmed set ever plays differently from an untrimmed one.

The model doesn't run the DMA transfers at the blanks or for the sound FIFOs either. `gsfrip` counts those that read
the cartridge and reports them. The rip fails if the trim would leave out a byte that one of them reads in its first
transfer, since the set would then play wrongly. What such a transfer reads after that depends on the order of the
console's interrupts, so the rip warns that the set may play differently from an untrimmed one. With Quintet's driver,
whose sound DMA reads each sample from the cartridge, the library keeps the whole of each sample, and the rip doesn't
warn.

Each mini has the tags `title`, `game`, `length`, `fade` and `utf8`, and `artist`, `year`, `copyright`, `gsfby` and
`tagger` where they're given. A song that loops also has `loop_start`, the time to the start of its loop, and
`loop_length`, the time of one pass. `length` is `loop_start` plus two passes, or a little less for a loop with no intro
whose first pass is a little shorter. A player that reads the two tags can play another number of passes. Other players
show them as metadata and play the file as `length` gives it. The title is the song's number, such as "Song 5" or
"Effect 12", with "(Unused)" after it where the game never plays it. With the GAX Sound Engine, the title and the
`artist` tag come from the song's text, and `--artist` replaces the artist. The library has no tags, except `_power_on`
in a set whose music sounds different at the game's first music after power-on (The Santa Clause 3). Its value is the
address of a 32-bit word that is 1 in the set. A player writes 0 to it before the boot for a play that comes after the
game's first music, and the set then plays as the game does at a later start. In Aero the Acro-Bat: Rascal Rival
Revenge, the game over's commands go on in silence after its last sound. Its length is the end of that sound, with a
fade of 1 s. Each song of Hugo: The Evil Mirror that ends has the end of its last sound as its length, with a fade of 1
s. The options below set the other tags.

Options:

- `-o DIR`, `--output DIR`: write the set to DIR
- `--list`: list the songs of each set
- `--only REGEX`: rip only the songs whose names or titles match, such as `"^Song 12$"`, in each set. A sound effect
  matches as `Effect N` too
- `--effects`: rip the sound effects too, where `gsfrip` can start them
- `--bgm`: rip only the music (the default)
- `--no-length`: skip the length analysis
- `--no-trim`: keep the whole image in the library
- `--margin S`: the seconds of play after the fade that the coverage still covers (default 10)
- `--jobs N`: the number of songs that run at once (default: the number of CPU threads)
- `--game`, `--artist`, `--year`, `--copyright`: the tags of those names. `--game` defaults to the image's file name.
  `--year` takes the date of the game's first release, YYYY-MM-DD.
- `--by NAME`, `--tagger NAME`: the `gsfby` and `tagger` tags, written only when given

## Building

You need Git, CMake 3.20 or later, and C and C++20 compilers. gsf builds on four libraries, which the repository
includes as submodules in `externals/`: xsflib for the PSF container and the frame of the rip tool, agblib for the Game
Boy Advance's code and the sound drivers, ntdlib for the ARM and 6502 interpreters that agblib uses and the ARM
assembler that writes the stub, and seqlib for the names of the files and agblib's work on songs. Clone with
`git clone --recursive`, or run `git submodule update --init` in a clone. zlib is downloaded and built along with gsf
when it isn't installed.

- **Windows:** Visual Studio 2022 or later with the "Desktop development with C++" workload and its "C++ Clang tools for
  Windows" component. The workload includes CMake. The component adds clang-cl. Configure with
  `cmake -S . -B build -A x64 -T ClangCL` instead of the configure command below. Run the commands in a Developer
  PowerShell or Developer Command Prompt.
- **macOS on Apple Silicon:** the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`).

Linux, Intel Macs, MSVC and 32-bit Windows aren't supported.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

The build makes `gsfrip` in `build`, or in `build/Release` on Windows.

`CMakePresets.json` has `release` and `debug` presets for the same steps: `cmake --preset release`,
`cmake --build --preset release` and `ctest --preset release`. The presets require CMake 3.23 or later. They don't
select clang-cl. On Windows, use the commands above.

## Known gaps

- The length of a song comes from its commands, not from the sound. A song that ends gets a second after its last
  command for its notes to die away. Where a note rings on for longer, the fade cuts it.
- The length tags count from the song's start, not from its first sound. A player that skips the silence at the start
  of a file plays a song's loop or end that much later. In the Classic NES Series, the tags count from the first frame
  that plays the song, 0.3 to 0.8 s after the console starts. A player that doesn't skip that silence plays the last 0.3
  to 0.8 s of a song that ends in the fade after its length. A sound effect shorter than that silence plays wholly in
  the fade, at a lower level. foo_input_gsf 3.0.23 skips the silence at its default settings.
- Three sound effects of Zelda II and four of Link no Bouken end up to 0.1 s before or after their length. The game's
  emulator runs the envelopes, the length counters and the linear counter of the NES's sound unit at other rates than
  the NES. The lengths follow the NES.
- A song plays as its commands give it. What a game's code changes while a song plays, such as a fade or a track
  that it mutes, stays out.
- Aero the Acro-Bat's sets play at different levels in different players. The game switches the sound off and on
  after it sets up its driver, and the stub does the same. mGBA 0.11 then plays the Direct Sound channels at half
  volume. foo_input_gsf 3.0.23 doesn't halve them and plays these sets louder. In each player, a set plays at the
  level that the game itself plays at in that player.
- Kingdom Hearts: Chain of Memories' ending song differs from the game in its last 5 s, at about -40 dBFS. The game
  repeats some blocks of the stream there, and the set doesn't. On the whole, the game is about 1 dB louder there. Of 102
  windows of 50 ms in the US release, 47 are within 1 dB, 41 are 1 to 3 dB off and 14 are 3 to 5.7 dB off. Of 103 in the
  European release, 57 are within 1 dB, 37 are 1 to 3 dB off and 9 are 3 to 5.2 dB off. Of 112 in the Japanese release,
  50 are within 1 dB, 26 are 1 to 3 dB off and 36 are 3 to 7.1 dB off. mGBA 0.11 plays both sides.

## Layout

```
src/gsf/             the writer of GSF files
src/rip/             the ripper: the stub, the model's runs and the drivers
src/tools/           gsfrip
externals/           xsflib, agblib, ntdlib and seqlib
tests/               the CTest suites
```

## Credits

The credits for the code that gsf builds on are in the READMEs of its libraries.

## Licence

gsf is under the MIT licence (`LICENSE`). `THIRD-PARTY-NOTICES.md` lists the libraries that gsf uses, and what a binary
distribution must include. This licence doesn't cover game data. Rips contain the code and sound data of a game and are
for personal use.
