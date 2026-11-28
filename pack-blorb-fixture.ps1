param(
    [Parameter(Mandatory)][string]$StoryPath,
    [Parameter(Mandatory)][string]$OutputPath,
    [Parameter(Mandatory)][string]$Title,
    [Parameter(Mandatory)][string]$Author,
    [string[]]$Pictures,
    [string[]]$PngPictures,
    [uint32]$FirstPictureId = 1,
    [string]$HookSample,
    [string]$AmbientSample,
    [switch]$CompressPictures
)

$ErrorActionPreference = 'Stop'
if ($Pictures -and $PngPictures) { throw 'Use either Layer 2 or PNG picture inputs' }

function Write-BigEndian([IO.BinaryWriter]$writer, [uint32]$value) {
    $data = [BitConverter]::GetBytes($value)
    if ([BitConverter]::IsLittleEndian) { [Array]::Reverse($data) }
    $writer.Write($data)
}

function Write-Chunk([IO.BinaryWriter]$writer, [string]$kind, [byte[]]$data) {
    $writer.Write([Text.Encoding]::ASCII.GetBytes($kind))
    Write-BigEndian $writer $data.Length
    $writer.Write($data)
    if ($data.Length % 2) { $writer.Write([byte]0) }
}

function Write-PngChunk([IO.BinaryWriter]$writer, [string]$kind, [byte[]]$data) {
    Write-BigEndian $writer $data.Length
    $type = [Text.Encoding]::ASCII.GetBytes($kind)
    $writer.Write($type)
    $writer.Write($data)
    $crc = [uint32]::MaxValue
    foreach ($sequence in @($type, $data)) {
        foreach ($byte in $sequence) {
            $crc = ($crc -shr 8) -bxor $crcTable[($crc -bxor $byte) -band 255]
        }
    }
    Write-BigEndian $writer ($crc -bxor [uint32]::MaxValue)
}

function Compress-PngRows([byte[]]$pixels) {
    $rows = [byte[]]::new(257 * 104)
    for ($y = 0; $y -lt 104; $y++) {
        # Exercise each standard filter in the compressed fixture.
        $filter = $y % 5
        $rows[$y * 257] = $filter
        for ($x = 0; $x -lt 256; $x++) {
            $offset = $y * 256 + $x
            $left = if ($x) { [int]$pixels[$offset - 1] } else { 0 }
            $up = if ($y) { [int]$pixels[$offset - 256] } else { 0 }
            $upLeft = if ($x -and $y) { [int]$pixels[$offset - 257] } else { 0 }
            $predict = switch ($filter) {
                1 { $left }
                2 { $up }
                3 { ($left + $up) -shr 1 }
                4 {
                    $dl = [Math]::Abs($up - $upLeft)
                    $du = [Math]::Abs($left - $upLeft)
                    $dul = [Math]::Abs($left + $up - 2 * $upLeft)
                    if ($dl -le $du -and $dl -le $dul) { $left }
                    elseif ($du -le $dul) { $up }
                    else { $upLeft }
                }
                default { 0 }
            }
            $rows[$y * 257 + $x + 1] = [byte](($pixels[$offset] - $predict) -band 255)
        }
    }
    $stream = [IO.MemoryStream]::new()
    try {
        $compressor = [IO.Compression.ZLibStream]::new($stream, [IO.Compression.CompressionLevel]::Optimal, $true)
        try { $compressor.Write($rows, 0, $rows.Length) } finally { $compressor.Dispose() }
        return ,$stream.ToArray()
    } finally {
        $stream.Dispose()
    }
}

function Convert-Layer2ToPng([string]$path) {
    $pixels = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $path).Path)
    if ($pixels.Length -ne 256 * 104) { throw "Expected a 256 x 104 picture in $path" }
    $stream = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($stream)
    try {
        $writer.Write([byte[]]@(137,80,78,71,13,10,26,10))
        Write-PngChunk $writer 'IHDR' ([byte[]]@(0,0,1,0,0,0,0,104,8,3,0,0,0))
        Write-PngChunk $writer 'PLTE' $palette
        if ($CompressPictures) {
            $zlib = Compress-PngRows $pixels
            $split = $zlib.Length -shr 1
            Write-PngChunk $writer 'IDAT' ([byte[]]($zlib[0..($split - 1)]))
            Write-PngChunk $writer 'IDAT' ([byte[]]($zlib[$split..($zlib.Length - 1)]))
            Write-PngChunk $writer 'IEND' ([byte[]]@())
            return ,$stream.ToArray()
        }
        $raw = [byte[]]::new(257 * 104)
        for ($y = 0; $y -lt 104; $y++) {
            [Array]::Copy($pixels, $y * 256, $raw, $y * 257 + 1, 256)
        }
        $size = $raw.Length
        $a = 1
        $b = 0
        foreach ($byte in $raw) {
            $a = ($a + $byte) % 65521
            $b = ($b + $a) % 65521
        }
        $zlib = [byte[]]::new($size + 11)
        $header = [byte[]]@(0x78,0x01,0x01,($size -band 255),($size -shr 8),
            (255 -bxor ($size -band 255)),(255 -bxor ($size -shr 8)))
        $header.CopyTo($zlib, 0)
        $raw.CopyTo($zlib, 7)
        [byte[]]$checksum = @(($b -shr 8),($b -band 255),($a -shr 8),($a -band 255))
        $checksum.CopyTo($zlib, $size + 7)
        Write-PngChunk $writer 'IDAT' $zlib
        Write-PngChunk $writer 'IEND' ([byte[]]@())
        return ,$stream.ToArray()
    } finally {
        $writer.Dispose()
    }
}

$story = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $StoryPath).Path)
$titleXml = [Security.SecurityElement]::Escape($Title)
$authorXml = [Security.SecurityElement]::Escape($Author)
$xml = [Text.Encoding]::UTF8.GetBytes("<ifindex version=`"1.0`" xmlns=`"http://babel.ifarchive.org/protocol/iFiction/`"><story><bibliographic><title>$titleXml</title><author>$authorXml</author></bibliographic></story></ifindex>")
$images = [Collections.Generic.List[byte[]]]::new()
if ($Pictures) {
    $crcTable = [uint32[]]::new(256)
    $palette = [byte[]]::new(768)
    for ($i = 0; $i -lt 256; $i++) {
        $crc = [uint32]$i
        for ($bit = 0; $bit -lt 8; $bit++) {
            if ($crc -band 1) { $crc = ($crc -shr 1) -bxor 0xEDB88320u }
            else { $crc = $crc -shr 1 }
        }
        $crcTable[$i] = $crc
        $palette[3*$i] = [byte]($i -band 224)
        $palette[3*$i+1] = [byte](($i -band 28) -shl 3)
        $palette[3*$i+2] = [byte](($i -band 3) -shl 6)
    }
    foreach ($file in $Pictures) { $images.Add((Convert-Layer2ToPng $file)) }
}
foreach ($file in $PngPictures) {
    $png = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $file).Path)
    if ($png.Length -lt 8 -or [BitConverter]::ToString($png, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') {
        throw "Expected a PNG image in $file"
    }
    $images.Add($png)
}
function Convert-PcmToAiff([string]$path, [switch]$ShortCue) {
    $pcm = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $path).Path)
    $frames = $pcm.Length
    if ($ShortCue) {
        if ($frames -lt 1200) { throw 'The cue is shorter than 1,200 samples' }
        $frames = 1200
    }
    if (!$frames) { throw 'The audio sample is empty' }
    $sampleBytes = [byte[]]::new($frames + 8)
    for ($i = 0; $i -lt $frames; $i++) {
        $gain = if ($ShortCue) { [Math]::Min(1, ($frames - 1 - $i) / 40) } else { 1 }
        $sampleBytes[$i + 8] = [byte](([int](($pcm[$i] - 128) * $gain)) -band 255)
    }
    $audio = [IO.MemoryStream]::new()
    $audioWriter = [IO.BinaryWriter]::new($audio)
    try {
        $audioWriter.Write([Text.Encoding]::ASCII.GetBytes('AIFF'))
        $common = [byte[]]@(0,1,($frames -shr 24),($frames -shr 16 -band 255),
            ($frames -shr 8 -band 255),($frames -band 255),0,8,0x40,0x0b,0xfa,0,0,0,0,0,0,0)
        Write-Chunk $audioWriter 'COMM' $common
        Write-Chunk $audioWriter 'SSND' $sampleBytes
        return ,$audio.ToArray()
    } finally {
        $audioWriter.Dispose()
    }
}
$sounds = [ordered]@{}
if ($HookSample) { $sounds['1'] = Convert-PcmToAiff $HookSample -ShortCue }
if ($AmbientSample) { $sounds['2'] = Convert-PcmToAiff $AmbientSample }
$resourceCount = 1 + $images.Count + $sounds.Count
$indexBytes = 4 + 12 * $resourceCount
$execOffset = 20 + $indexBytes
$imageOffset = $execOffset + 8 + $story.Length + $story.Length % 2
$length = $imageOffset - 8 + 8 + $xml.Length + $xml.Length % 2
foreach ($image in $images) { $length += 8 + $image.Length + $image.Length % 2 }
foreach ($sound in $sounds.Values) { $length += 8 + $sound.Length + $sound.Length % 2 }
$absoluteOutput = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
$writer = [IO.BinaryWriter]::new([IO.File]::Create($absoluteOutput))
try {
    $writer.Write([Text.Encoding]::ASCII.GetBytes('FORM'))
    Write-BigEndian $writer $length
    $writer.Write([Text.Encoding]::ASCII.GetBytes('IFRS'))
    $writer.Write([Text.Encoding]::ASCII.GetBytes('RIdx'))
    Write-BigEndian $writer $indexBytes
    Write-BigEndian $writer $resourceCount
    $writer.Write([Text.Encoding]::ASCII.GetBytes('Exec'))
    Write-BigEndian $writer 0
    Write-BigEndian $writer $execOffset
    for ($i = 0; $i -lt $images.Count; $i++) {
        $writer.Write([Text.Encoding]::ASCII.GetBytes('Pict'))
        Write-BigEndian $writer ($FirstPictureId + $i)
        Write-BigEndian $writer $imageOffset
        $imageOffset += 8 + $images[$i].Length + $images[$i].Length % 2
    }
    foreach ($number in $sounds.Keys) {
        $writer.Write([Text.Encoding]::ASCII.GetBytes('Snd '))
        Write-BigEndian $writer $number
        Write-BigEndian $writer $imageOffset
        $sound = $sounds[$number]
        $imageOffset += 8 + $sound.Length + $sound.Length % 2
    }
    Write-Chunk $writer 'GLUL' $story
    foreach ($image in $images) { Write-Chunk $writer 'PNG ' $image }
    foreach ($sound in $sounds.Values) { Write-Chunk $writer 'FORM' $sound }
    Write-Chunk $writer 'IFmd' $xml
} finally {
    $writer.Dispose()
}
