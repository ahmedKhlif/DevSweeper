@echo off
SET PATH=C:\msys64\mingw64\bin;C:\msys64\usr\bin;%PATH%
:: --path skips the drive prompt, so the first answer must be the ecosystem choice.
:: Feed: "A" for all ecosystems, Enter for blacklist, Enter for sort, "none" to avoid deletion.
(echo A & echo. & echo. & echo none & echo.) | .\DevSweeper.exe --dry-run --path "C:\Users\Asus TUF\Downloads\projet" --depth 2 > menu_test.txt 2>&1
type menu_test.txt
