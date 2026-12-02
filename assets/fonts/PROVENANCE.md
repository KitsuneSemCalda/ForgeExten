# Provenance of the fonts

## LiberationSans-Regular.ttf

- Source: Liberation Fonts 2.1.5, `liberation-fonts-ttf-2.1.5.tar.gz`, from
  https://github.com/liberationfonts/liberation-fonts (release file
  `files/7261482/liberation-fonts-ttf-2.1.5.tar.gz`), downloaded on 2026-12-01.
- SHA-256 of the file as used here, unmodified:
  `76d04c18ea243f426b7de1f3ad208e927008f961dc5945e5aad352d0dfde8ee8`.
  The copy in Arch Linux's `ttf-liberation` 2.1.5-2 differs from it
  (`baccc64b…3bee`), so that one is not used.
- License: SIL Open Font License 1.1, in `LiberationSans-LICENSE.txt` as the
  release ships it. Copyright: Digitized data copyright (c) 2010 Google
  Corporation, with Reserved Font Arimo, Tinos and Cousine; Copyright (c) 2012
  Red Hat, Inc., with Reserved Font Name Liberation.
- Use: embedded unmodified in the executable and read with `stb_truetype`.
  The OFL asks that each copy carries the copyright notice and the license: the
  license text is embedded too and `ForgeExten licenses` prints it. A subset or
  any other change would be a Modified Version and could not be called
  Liberation, so the file must not be altered here.
- Checks run: the name table of the file (version 2.1.5, OFL 1.1), the license
  text against the one of the Arch package (equal), the hash against the
  release tarball. Checks not run: ScanCode (not installed). No code was copied:
  only a font file.
- Written with the help of an AI agent, which downloaded and compared the files;
  the license reading is engineering due diligence, not legal advice.
