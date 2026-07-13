$content = "test data " * 1000
$dirs = @(
    "C:\Users\Asus TUF\Downloads\projet\test_crash\node_modules\deep",
    "C:\Users\Asus TUF\Downloads\projet\test_crash\build\output",
    "C:\Users\Asus TUF\Downloads\projet\test_crash\.venv\lib"
)
foreach ($dir in $dirs) {
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
}
[System.IO.File]::WriteAllText("C:\Users\Asus TUF\Downloads\projet\test_crash\node_modules\deep\file.txt", $content)
[System.IO.File]::WriteAllText("C:\Users\Asus TUF\Downloads\projet\test_crash\build\output\out.txt", $content)
[System.IO.File]::WriteAllText("C:\Users\Asus TUF\Downloads\projet\test_crash\.venv\lib\venv.txt", $content)
