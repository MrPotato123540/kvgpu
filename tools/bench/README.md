# CPU benchmark for the KV260

Runs the engine **without graphics** and measures the CPU time of a frame. No monitor, keyboard or network needed.

```sh
# First with the test scenes in the package
./run_bench.sh --out test

# Then with your own copy of the game (the folder with config/ and maps/)
./run_bench.sh --game "/home/petalinux/Amnesia The Dark Descent" --out report
```

The package holds *The Dark Descent* and *A Machine for Pigs*. The script sees from the folder which program to start.

Options: `--frames 900` sets the measured frames per map, `--maps "maps/main/ch01/a.map maps/main/ch02/b.map"` the maps.

The report has one CSV file per map (a line per frame, times in microseconds), `summary.txt`, `system.txt` and the engine's logs. It names maps and resource files but holds no game content. Saves, settings and the game folder are not touched.
