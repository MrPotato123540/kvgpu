# PC preview

Opens the game in a window. The picture comes from the **bit-exact software model** of our GPU, not from your graphics card, so a few frames per second are normal.

```sh
# First with the test scenes: 20 frames of each map, then quit
./onizleme.sh --tour 20 --out test

# Then with your own copy of the game (the folder with config/ and maps/)
./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out report
```

Without `--tour` the game starts with its normal menu and you can play.

To look at single frames, write every 10th one to a folder (`.ppm`, 3 MB each):

```sh
mkdir -p "$HOME/frames"
KVGPU_DUMP="$HOME/frames 10" ./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out report
```

These files show the game, so do not share them.

The report has `tur1.json`, `tur2.json` and so on, or `oyun.json` after playing. They hold only numbers: draws, triangles, overdraw and texture reads. The engine's log is kept apart in `gunluk/` because it names maps and files. Saves, settings and the game folder are not touched; the package keeps its own in `home/`.
