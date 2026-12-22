# Whirl

Can't decide? Don't. Whirl spins a reel of your games, your dinners or anything else you put on it, slows down one agonizing card at a time, and lands on one.

![Whirl landing on a dinner](docs/whirl.png)

- **Your games are already on it.** Whirl reads what's installed in Steam (your own added games too) and Lutris, covers and all, and Enter starts the one it lands on. It only reads their files, and never goes online.
- **Make your own wheels.** A wheel is a name and a list, one choice per line: dinners, films, chores, whose turn it is.
- **"Not tonight" sticks.** Turn a pick down and it's off the wheel until five in the morning. Do it often enough and the reel will have opinions about you.
- **No instant repeats.** The last few picks sit out, up to five and never more than half the wheel. Among the rest, every card has the same chance.

It follows the [Omarchy](https://omarchy.org) theme, language and window rounding live, and falls back to a dark theme anywhere else.

## Shortcuts

| Key | Action |
|---|---|
| `Space` | Spin, or hurry a spin along |
| `Enter` | Open the pick and close Whirl |
| `V` | Not tonight: throw it off and spin again |
| `U` | Bring back everything thrown off |
| `←` `→` or `1`–`9` | Switch wheels |
| `N` | New wheel |
| `E` | Edit this wheel |
| `M` | Sound on or off |
| `?` | Show or hide the shortcuts |
| `Q` | Quit |

## Wheel files

Wheels are plain text in `~/.config/whirl/`, one `.txt` file each, so you can write them in any editor or from a script. Whirl picks up changes while it runs.

```text
# Lines like this are notes.
🍝 Pasta night | https://example.com/pasta | ~/Pictures/pasta.jpg
🌮 Tacos | https://example.com/tacos
Leftovers
```

After the name come a link to open and a picture for the card. Both are optional. A link can be a web page, a file, or anything else your desktop knows how to open, such as `steam://rungameid/620`.

What was picked and turned down is kept in `~/.local/state/whirl/state.json`.

## Build and install

Whirl is C++ and Qt Quick, and needs CMake and Qt 6 (`qt6-base qt6-declarative qt6-svg qt6-wayland` on Arch). Sound plays through PipeWire's `pw-cat`; without it Whirl is silent.

```sh
bin/build
cmake --install build --prefix ~/.local
```

That puts Whirl in your app launcher. `bin/test` runs the tests, with no display needed. To uninstall, run `xargs rm < build/install_manifest.txt`.

## License

MIT. Built from the starter files of the Omarchy apps by David Heinemeier Hansson.
