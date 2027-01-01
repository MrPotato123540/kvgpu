# PC preview

Opens the game in a window. The picture comes from the **bit-exact software model** of our GPU, not from your graphics card, so a few frames per second are normal.

```sh
# First with the test scenes: 20 frames of each map, then quit
./onizleme.sh --tour 20 --out test

# Then with your own copy of the game (the folder with config/ and maps/)
./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out report
./onizleme.sh --game "$HOME/Amnesia A Machine For Pigs" --tour 60 --out report-pigs
```

Both games are in the package, each with its own program. The script sees from the folder which one to start. `--program amnesia-a-machine-for-pigs` chooses by hand. The test scenes of the second game are in `testgame-pigs`.

Without `--tour` the game starts with its normal menu and you can play.

To look at single frames, write every 10th one to a folder (`.ppm`, 3 MB each):

```sh
mkdir -p "$HOME/frames"
KVGPU_DUMP="$HOME/frames 10" ./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out report
```

These files show the game, so do not share them.

The report has `tur1.json`, `tur2.json` and so on, or `oyun.json` after playing. They hold only numbers: draws, triangles, pixels, overdraw and texture reads. `per_frame` has means and percentiles, `each_frame` one value for every frame. The engine's log is kept apart in `gunluk/` because it names maps and files. Saves, settings and the game folder are not touched; the package keeps its own in `home/`.
