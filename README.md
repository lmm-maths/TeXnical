# TeXnical

TeXnical is a lightweight LaTeX editor.

## Features
Currently, it supports

 - Root-detection for the main `.tex` to be sent to the compiler,
 - Selection between `pdflatex`, `xelatex`, `lualatex` and `latex` (the last one with rather limited support),
 - Smart compilation with error feedback
 - Multiple built-in templates for LaTeX files,
 - Shipped LaTeX compiler so that the user doesn't have to install their own,
 - Touchscreen-friendly PDF and editor,
 - Bidirectional PDF jumping, similar to the Overleaf one,
 - Automatic hint for package installation should there be one because of missing package (our backend, TinyTeX, is rather minimal in terms of packages. Providing this would be quite convenient, in my opinion.),
 - Session and hot-exit (if you don't know what this is, go check out Visual Studio Code. They got rather detalied docs that happen to also explain the jargon in the remainder of this list of features),
 - Color scheme,
 - Good and (hopefully) fast LaTeX lexer that tolerates nesting,
 - A simple symbol palette holding many important and common LaTeX math symbols,
 - Various source editor's must-haves like auto-closing and auto-wrapping
 - Good indexer that scans and runs Bib(La)TeX and other formats alike
 - Helper dialogs for table-building, `TikZ`-designing and alike,
 - Multi-cursor selection,
 - Command palette,
 - Regex search,
 - Spellchecking, as well as the long-awaited
 - Git integration (without really having to install Git)

## Todo
We still need to work on numerous other features, such as
 - Building a better engine
 - Allowing locally installed LaTeX or Git command to be used by default
 - More context-aware autocompletions
 - Keybindings for other editors like Kate or Sublime Text (though users can already configure keybindings manually via the Preferences dialog)
 - Spellchecking for more languages
 - Lexers for more languages
 - Better ergonomics for aux files and PDF files,
 - Et cetera.

### Current status
TeXnical is not quite stable yet. If you happen to find out any bugs, feel free to raise an issue; if you've done something, no matter propelled by our adoption of GPL version 3 or not, please share with us your work via pull request! You can also become a proud countributor of TeXnical then.

## Installation
You can use our binaries, should there be any. Otherwise,

### Build it yourself
Ideally speaking, besides Qt, all other libraries are available in the form of pre-built binaries on three platforms supported by TeXncal, namely Windows, macOS and Linux.

> Note: for macOS users, you may have to compile yourself. Since Apple is known for its strict developer's distribution criteria, I'm not sure if the app could be delivered normally, let alone being opened, despite the potential provision of a binary.

You can install Qt via its online binary at the website of qt.io, which shouldn't take much time should the selected components to be installed be minimal (e.g., by just keeping `core`, `widgets`, `gui`,`pdf`, `concurrent` and `network`, they are the must-haves).

By default, Qt installer binary ships with Qt Creator (but I'm not sure the latest versions of Qt installers. Maybe not. Who knows), in this case please launch Qt Creator and open the `CMakeLists.txt` file on the root. If not, run the commands

```bash
mkdir build; cd build
cmake .. -DCMAKE_BULID_TYPE=Release
# if Windows
mingw32-make
# if quasi-UNIX
make
```

The details are available via simple online searches.
