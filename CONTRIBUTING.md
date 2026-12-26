# Contributing

Thank you for looking! Games, bug reports and ideas are welcome from everyone. Changes to the code need a maintainer's approval, first as an
idea and then as code.

## Reporting a bug

Open an issue with the bug form. The most useful things are the steps, the device or computer, and any text Kirabako printed. For a game,
attach the `.kbx` or a small script that shows the problem. On the console, Settings → About → hold L + R opens developer mode, which has
an error log.

## Sharing a game

Open an issue with the game form, or link to your own repository. Your game stays yours, under your own licence. Please only send
names, art and music you made or may use.

## Changing the code

1. **Ask first.** Open an issue that says what you would like to change and why, and wait for a maintainer to agree.
2. After that a maintainer invites you, and you can open a pull request. Please keep it to what was agreed.
3. A maintainer reviews it and merges it, or says what is missing. Nobody merges their own change into `main` without that.

Changes that nobody agreed to may be closed without a review. The licence lets you change your own copy in any way you like.


```sh
cmake -S . -B build -DKIRABAKO_WERROR=ON
cmake --build build -j8
ctest --test-dir build --output-on-failure
```

Things that must stay true:

1. **Five colours.** Drawing goes through palette numbers. `test_enforcement` checks it.
2. **Same pictures everywhere.** `test_golden` compares frames on every platform. Change a golden value only when a picture is meant to
   change, and say so in the pull request.
3. **Old cartridges keep working.** Add to the Lua and C interfaces, never remove or rename. New functions go into `docs/LUA_API.md` and
   `docs/CHEATSHEET.md`; `test_docs` fails otherwise.
4. **No new dependencies** without talking about it first.
5. A fix comes with a test where that is practical. Match the style of the file you are in.

`scripts/make-screenshots.sh build` makes the pictures in `docs/images` again.
