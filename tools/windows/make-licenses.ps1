# Collects the license texts of everything built into Timewind into one file, from the sources of
# this very build, so the texts always match the versions used. Stops the build if one is missing.
param([Parameter(Mandatory)] [string] $Juce, [Parameter(Mandatory)] [string] $OnnxRuntime, [Parameter(Mandatory)] [string] $Out)
$ErrorActionPreference = 'Stop'
$m = Join-Path $Juce 'modules'
$parts = @(
    @('VST3 SDK (Steinberg Media Technologies GmbH), MIT', "$m/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt"),
    @('FLAC, BSD', "$m/juce_audio_formats/codecs/flac/Flac Licence.txt"),
    @('Ogg Vorbis, BSD', "$m/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt"),
    @('jpeglib, Independent JPEG Group', "$m/juce_graphics/image_formats/jpglib/README"),
    @('libpng', "$m/juce_graphics/image_formats/pnglib/LICENSE"),
    @('zlib', "$m/juce_core/zip/zlib/LICENSE"),
    @('HarfBuzz, Old MIT', "$m/juce_graphics/fonts/harfbuzz/COPYING"),
    @('ONNX Runtime (Microsoft Corporation), MIT', "$OnnxRuntime/LICENSE"),
    @('ONNX Runtime, third-party notices', "$OnnxRuntime/ThirdPartyNotices.txt"),
    @('SheenBidi, and the MediaPipe hand models (Google LLC, converted to ONNX), Apache License 2.0', "$m/juce_graphics/unicode/sheenbidi/LICENSE")
)
$text = New-Object System.Text.StringBuilder
[void] $text.AppendLine('Timewind contains the software below. Each part keeps its own license.')
[void] $text.AppendLine('It is made with JUCE (juce.com), used under the JUCE 8 license.')
[void] $text.AppendLine('VST is a registered trademark of Steinberg Media Technologies GmbH.')
foreach ($p in $parts) {
    $body = (Get-Content -LiteralPath $p[1] -Raw).Trim()
    if (-not $body) { throw "Empty license file: $($p[1])" }
    [void] $text.AppendLine().AppendLine('=' * 78).AppendLine($p[0]).AppendLine('=' * 78).AppendLine().AppendLine($body)
}
# The build must never pick up the older VST3 SDK, which cannot be published without a signed agreement.
if ((Get-Content -LiteralPath $parts[0][1] -Raw) -notmatch 'MIT License') { throw 'This JUCE does not contain the MIT-licensed VST3 SDK' }
[IO.File]::WriteAllText([IO.Path]::GetFullPath((Join-Path (Get-Location) $Out)), $text.ToString())
Write-Host "Wrote $Out from $($parts.Count) license files"
