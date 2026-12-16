# Decodes every tests/data/*.jpg with Windows' GDI+ codec into *.ref.png.
Add-Type -AssemblyName System.Drawing
$data = Join-Path (Split-Path $PSScriptRoot -Parent) 'tests/data'
Get-ChildItem (Join-Path $data '*.jpg') | ForEach-Object {
    $image = [System.Drawing.Image]::FromFile($_.FullName)
    $image.Save((Join-Path $data ($_.BaseName + '.ref.png')), [System.Drawing.Imaging.ImageFormat]::Png)
    $image.Dispose()
}
