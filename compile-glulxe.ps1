param(
    [string]$Toolchain = (Join-Path $PSScriptRoot '../../tmp/z88dk'),
    [switch]$IncludeDispatcher,
    [switch]$OperandBankProbe,
    [switch]$TextGame,
    [switch]$CloakProbe,
    [switch]$PictureProbe,
    [switch]$CloakIllustrated,
    [switch]$CloakSampled,
    [switch]$NarrowFont,
    [switch]$StoryLibrary,
    [switch]$LibraryIllustrated,
    [switch]$StandaloneBlorb,
    [switch]$PlayerOnly,
    [switch]$SaveRestore,
    [switch]$GreyTheme,
    [switch]$WideFont
)

$ErrorActionPreference = 'Stop'
$toolchainPath = (Resolve-Path $Toolchain).Path
$upstream = Join-Path $PSScriptRoot 'upstream/glulxe-glulxe-0.6.1'
$glkHeaders = Join-Path $PSScriptRoot 'upstream/cheapglk'
$buildPath = Join-Path $PSScriptRoot 'build/glulxe-objects'
$originalPath = $env:Path
$originalConfig = $env:ZCCCFG
if (@($OperandBankProbe, $IncludeDispatcher, $TextGame, $CloakProbe, $PictureProbe, $CloakIllustrated, $CloakSampled, $StoryLibrary, $LibraryIllustrated, $StandaloneBlorb).Where({ $_ }).Count -gt 1) { throw 'Select one build mode' }
if ($LibraryIllustrated) {
    $StoryLibrary = $CloakIllustrated = $NarrowFont = [switch]::Present
}
if ($CloakSampled) { $CloakIllustrated = [switch]::Present }
if ($StandaloneBlorb) { $CloakIllustrated = [switch]::Present }
if ($WideFont -and (!$StandaloneBlorb -or $NarrowFont)) {
    throw 'WideFont requires StandaloneBlorb and cannot be combined with NarrowFont'
}
if ($StandaloneBlorb -and !$WideFont) { $NarrowFont = [switch]::Present }
if ($SaveRestore -and !$StandaloneBlorb) { throw 'SaveRestore requires StandaloneBlorb' }
if ($PlayerOnly -and !$StandaloneBlorb) { throw 'PlayerOnly requires StandaloneBlorb' }
if ($GreyTheme -and !$StandaloneBlorb) { throw 'GreyTheme requires StandaloneBlorb' }
$blackTheme = $StandaloneBlorb -and !$GreyTheme
if ($NarrowFont -and !$CloakIllustrated) { throw 'NarrowFont requires CloakIllustrated or CloakSampled' }
if ($CloakIllustrated) { $CloakProbe = [switch]::Present }
if ($CloakProbe -or $PictureProbe -or $StoryLibrary) { $TextGame = [switch]::Present }
New-Item -ItemType Directory -Force $buildPath | Out-Null

Copy-Item (Join-Path $upstream '*.h') -Destination $buildPath -Force
$headerPath = Join-Path $buildPath 'glulxe.h'
$header = Get-Content -LiteralPath $headerPath -Raw
$header = $header -replace '(?m)^#define (FLOAT_SUPPORT|DOUBLE_SUPPORT) \(1\)', '/* Disabled for the Next integer-only compile */'
$header = $header.Replace('#include "glk.h"', "#include `"glk.h`"`n#include `"story-memory.h`"")
$memoryMacros = @'
#define Mem1(adr)  (Verify(adr, 1), story_read_byte(adr))
#define Mem2(adr)  (Verify(adr, 2), story_read_halfword(adr))
#define Mem4(adr)  (Verify(adr, 4), story_read_word(adr))
#define MemW1(adr, vl)  (VerifyW(adr, 1), story_write_byte(adr, vl))
#define MemW2(adr, vl)  (VerifyW(adr, 2), story_write_halfword(adr, vl))
#define MemW4(adr, vl)  (VerifyW(adr, 4), story_write_word(adr, vl))
'@
$pattern = '(?m)^#define Mem1\(adr\)[^\n]*\n(?:#define Mem[^\n]*\n){5}'
if ([regex]::Matches($header, $pattern).Count -ne 1) { throw 'Unexpected Glulxe memory macros' }
$header = $header -replace $pattern, ($memoryMacros + "`n")
if ($OperandBankProbe -or $TextGame) {
    $stackMacros = @'
#define Stk1(adr) (VerifyStk(adr, 1), vm_stack_read_byte(adr))
#define Stk2(adr) (VerifyStk(adr, 2), vm_stack_read_halfword(adr))
#define Stk4(adr) (VerifyStk(adr, 4), vm_stack_read_word(adr))
#define StkW1(adr, vl) (VerifyStk(adr, 1), vm_stack_write_byte(adr, vl))
#define StkW2(adr, vl) (VerifyStk(adr, 2), vm_stack_write_halfword(adr, vl))
#define StkW4(adr, vl) (VerifyStk(adr, 4), vm_stack_write_word(adr, vl))
'@
    $stackPattern = '(?ms)^#define Stk1\(adr\).*?(?=^/\* Some useful structures\.)'
    if ([regex]::Matches($header, $stackPattern).Count -ne 1) { throw 'Unexpected Glulxe stack macros' }
    $header = $header -replace $stackPattern, ($stackMacros + "`n`n")
}
Set-Content -LiteralPath $headerPath -Value $header -Encoding ascii

Push-Location $buildPath
try {
    $env:Path = "$toolchainPath\bin;$originalPath"
    $env:ZCCCFG = Join-Path $toolchainPath 'lib/config'
    $units = @('operand', 'funcs', 'string')
    if ($IncludeDispatcher) { $units += 'exec' }
    if ($OperandBankProbe) { $units = @('operand', 'funcs') }
    if ($TextGame) { $units = @('operand', 'funcs', 'exec') }
    foreach ($unit in $units) {
        $source = Join-Path $upstream "$unit.c"
        if ($unit -eq 'exec') {
            & (Join-Path $PSScriptRoot 'split-dispatch.ps1') -Source $source -Destination "$unit.c" -TextGame:$TextGame -CloakProbe:$CloakProbe -CloakIllustrated:$CloakIllustrated -SaveRestore:$SaveRestore -ResidentHandlers exec-resident.c -OverlayHandlers exec-overlay.c
        } else {
            Copy-Item -LiteralPath $source -Destination . -Force
        }
        Write-Host "Compiling $unit"
        $placement = @()
        $object = "$unit.o"
        if ($OperandBankProbe -or $TextGame) {
            $placement = @('--codesegBANK_36', '--constsegBANK_36')
            $object = "$unit-bank.o"
        }
        & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --max-allocs-per-node100 @placement "-I$glkHeaders" "-I$PSScriptRoot" -c -o $object "$unit.c"
        if ($LASTEXITCODE -ne 0) { throw "z88dk failed compiling $unit with code $LASTEXITCODE" }
        $sections = & (Join-Path $toolchainPath 'bin/z88dk-z80nm.exe') $object
        if ($LASTEXITCODE -ne 0) { throw "Could not inspect sections in $object" }
        $sections | Select-String '^  Section .*: [1-9][0-9]* bytes$' | ForEach-Object { $_.Line }
    }
    if ($OperandBankProbe) {
        & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy -startup=1 -zorg=32768 -pragma-define:REGISTER_SP=49136 -create-app -subtype=nex -m -DGLULXE_OPERAND_PROBE "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -o ../operand-probe ../../probe.c ../../story-memory.c ../../glulxe-operand-probe.c operand-bank.o funcs-bank.o
        if ($LASTEXITCODE -ne 0) { throw 'Could not link the banked operand probe' }
    }
    if ($TextGame) {
        $output = '../text-game'
        $profile = @()
        $hostStack = 49136
        $origin = 32768
        $startup = 1
        $extraSources = @()
        if ($StoryLibrary) {
            $libraryFolder = if ($LibraryIllustrated) { '../story-library-illustrated' } else { '../story-library' }
            New-Item -ItemType Directory -Path $libraryFolder -Force | Out-Null
            $output = "$libraryFolder/text-game"
            $profile += '-DNEXT_STORY_LIBRARY'
            $origin = 24576
            $libraryProfile = @()
            if ($LibraryIllustrated) { $libraryProfile += '-DNEXT_LIBRARY_MEDIA' }
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 --bsssegBANK_42 @libraryProfile -c -o story-library.o ../../story-library.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the story library bank' }
            $extraSources += 'story-library.o'
            $glazer = Join-Path $PSScriptRoot '../toolchain-zilf-1.10/bin/glazer.exe'
            if (!$LibraryIllustrated) {
                & $glazer ../../beacon.asm -o "$libraryFolder/BEACON.ULX"
                if ($LASTEXITCODE -ne 0) { throw 'Could not assemble the library test game' }
            }
            & $glazer ../../command.asm -o "$libraryFolder/COMMAND.ULX"
            if ($LASTEXITCODE -ne 0) { throw 'Could not assemble the library command fixture' }
        }
        if ($CloakProbe) {
            $cloakFolder = if ($CloakIllustrated) { '../cloak-illustrated' } else { '../cloak-zilf' }
            if ($SaveRestore) { $cloakFolder = '../cloak-illustrated-save' }
            if (!$PlayerOnly) {
                & (Join-Path $PSScriptRoot 'build-cloak.ps1') -Illustrated:$CloakIllustrated -SaveRestore:$SaveRestore
                Copy-Item -LiteralPath "$cloakFolder/cloak.ulx" -Destination "$cloakFolder/GAME.ULX"
            }
            if ($StandaloneBlorb) {
                $standaloneFolder = '../story-blorb'
                if ($SaveRestore) { $standaloneFolder = '../story-blorb-save' }
                if ($GreyTheme) {
                    $standaloneFolder += '-grey'
                }
                if ($WideFont) {
                    $standaloneFolder += '-wide'
                }
                if ($blackTheme) {
                    $profile += @('-DNEXT_BLACK_THEME', '-pragma-define:CRT_OTERM_TEXT_COLOR=71',
                        '-pragma-define:CRT_OTERM_BACKGROUND_COLOR=71')
                }
                New-Item -ItemType Directory -Path $standaloneFolder -Force | Out-Null
                $output = "$standaloneFolder/text-game"
                $profile += '-DNEXT_STANDALONE_BLORB'
            } elseif (!$StoryLibrary) {
                $output = "$cloakFolder/text-game"
            }
            $profile += '-DNEXT_CLOAK_PROBE'
            $origin = 24576
            if ($CloakIllustrated) {
                $profile += @('-DNEXT_PICTURE_PROBE', '-DNEXT_ILLUSTRATED_CLOAK')
                if ($NarrowFont) {
                    $profile += '-DNEXT_NARROW_FONT'
                    $startup = 5
                }
                if ($CloakSampled) { $profile += '-DNEXT_CLOAK_AUDIO' }
                if (!$PlayerOnly) {
                    & (Join-Path $PSScriptRoot 'convert-cloak-pictures.ps1') -Illustrated -Output (Join-Path $PSScriptRoot 'build/cloak-illustrated')
                }
            }
        } elseif ($PictureProbe) {
            & (Join-Path $PSScriptRoot 'convert-cloak-pictures.ps1')
            $glazer = Join-Path $PSScriptRoot '../toolchain-zilf-1.10/bin/glazer.exe'
            & $glazer ../../picture-scene.asm -o ../pictures/GAME.ULX
            if ($LASTEXITCODE -ne 0) { throw 'Could not assemble the picture scene' }
            $output = '../pictures/text-game'
            $profile = @('-DNEXT_PICTURE_PROBE', '-pragma-define:CRT_OTERM_WINDOW_Y=16', '-pragma-define:CRT_OTERM_WINDOW_HEIGHT=8')
            $extraSources = @('../../next-picture.c')
        } elseif (!$StoryLibrary) {
            $glazer = Join-Path $PSScriptRoot '../toolchain-zilf-1.10/bin/glazer.exe'
            & $glazer ../../beacon.asm -o ../GAME.ULX
            if ($LASTEXITCODE -ne 0) { throw 'Could not assemble the test game' }
        }
        # Clear the z88dk terminal's pause-on-scroll bit so replay and keyboard
        # input both continue at the game's command prompts.
        $resident = @()
        if ($CloakProbe) {
            Copy-Item -LiteralPath (Join-Path $upstream 'search.c') -Destination . -Force
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --max-allocs-per-node100 --codesegBANK_37 --constsegBANK_37 "-I$glkHeaders" "-I$PSScriptRoot" -c -o search-bank.o search.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Glulxe search routines' }
            $screenProfile = @()
            if ($CloakIllustrated) { $screenProfile = @('-DNEXT_ILLUSTRATED_CLOAK') }
            if ($NarrowFont) { $screenProfile += '-DNEXT_NARROW_FONT' }
            if ($blackTheme) { $screenProfile += '-DNEXT_BLACK_THEME' }
            if ($StandaloneBlorb) { $screenProfile += '-DNEXT_STANDALONE_BLORB' }
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_37 --constsegBANK_37 --bsssegBANK_37 @screenProfile "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -c -o cloak-screen.o ../../cloak-screen.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Cloak status and string bank' }
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_37 --constsegBANK_37 "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -c -o exec-overlay.o exec-overlay.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Cloak opcode overlay' }
            $resident = @('exec-resident.c', 'cloak-screen.o', 'exec-overlay.o', 'search-bank.o')
            if ($CloakIllustrated) {
                $pictureProfile = @('-DNEXT_ILLUSTRATED_CLOAK')
                if ($StandaloneBlorb) { $pictureProfile += '-DNEXT_STANDALONE_BLORB' }
                if ($CloakSampled -or $StandaloneBlorb) { $pictureProfile += '-DNEXT_CLOAK_AUDIO' }
                & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 @pictureProfile -c -o next-picture.o ../../next-picture.c
                if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Layer 2 driver bank' }
                $extraSources += 'next-picture.o'
                if ($NarrowFont -or $SaveRestore) {
                    $readerProfile = @('-DNEXT_BANKED_READER')
                    $profile += '-DNEXT_BANKED_READER'
                    if ($NarrowFont) { $readerProfile += '-DNEXT_NARROW_FONT' }
                    if ($CloakSampled -or $StandaloneBlorb) { $readerProfile += '-DNEXT_CLOAK_AUDIO' }
                    if ($StandaloneBlorb) { $readerProfile += '-DNEXT_STANDALONE_BLORB' }
                    & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 @readerProfile -c -o cloak-reader-bank.o ../../cloak-reader.c
                    if ($LASTEXITCODE -ne 0) { throw 'Could not compile the banked text reader' }
                    $extraSources += 'cloak-reader-bank.o'
                } else {
                    $extraSources += '../../cloak-reader.c'
                }
                $profile += @('-pragma-define:CRT_OTERM_WINDOW_Y=14', '-pragma-define:CRT_OTERM_WINDOW_HEIGHT=10')
                if (!$NarrowFont) { $profile += '-pragma-redirect:CRT_OTERM_FONT_8X8=_font_8x8_clairsys' }
                if ($CloakSampled) {
                    & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 -DNEXT_CLOAK_AUDIO -c -o cloak-audio.o ../../audio-probe.c
                    if ($LASTEXITCODE -ne 0) { throw 'Could not compile banked sampled audio' }
                    $extraSources += 'cloak-audio.o'
                }
                if ($CloakSampled -or $StandaloneBlorb) {
                    # Retain the z88dk line editor and poll audio between keyboard scans.
                    $driver = Join-Path $toolchainPath 'libsrc/_DEVELOPMENT/target/zx/driver/terminal/zx_01_input_kbd_inkey/zx_01_input_inkey_iterm_msg_getc.asm'
                    $keyboard = Get-Content -LiteralPath $driver -Raw
                    $keyboardConfig = Join-Path $toolchainPath 'libsrc/_DEVELOPMENT/target/zxn/config_zxn_private.inc'
                    $keyboard = $keyboard.Replace('INCLUDE "config_private.inc"', "INCLUDE `"$keyboardConfig`"")
                    $scan = '(?m)^(\s*call )asm_in_inkey\b'
                    if ([regex]::Matches($keyboard, $scan).Count -ne 2) { throw 'Unexpected z88dk keyboard driver' }
                    $keyboard = $keyboard -replace $scan, '${1}audio_keyboard_scan'
                    $delay = '(?m)^(\s*call )asm_z80_delay_ms\b'
                    if ([regex]::Matches($keyboard, $delay).Count -ne 1) { throw 'Unexpected z88dk keyboard delay' }
                    $keyboard = $keyboard -replace $delay, '${1}next_keyboard_delay'
                    $keyboard += @'

EXTERN _next_audio_poll, next_keyboard_delay
audio_keyboard_scan:
    push bc
    push de
    push ix
    call _next_audio_poll
    pop ix
    pop de
    pop bc
    jp asm_in_inkey
'@
                    Set-Content -LiteralPath audio-keyboard.asm -Value $keyboard -Encoding ascii
                    $extraSources += @('audio-keyboard.asm', '../../next-keyboard-delay.asm')
                    $profile += @('-pragma-define:CRT_ITERM_INKEY_DEBOUNCE=15',
                        '-pragma-define:CRT_ITERM_INKEY_REPEAT_START=500',
                        '-pragma-define:CRT_ITERM_INKEY_REPEAT_RATE=75')
                }
            } else {
                $profile += @('-pragma-define:CRT_OTERM_WINDOW_Y=1', '-pragma-define:CRT_OTERM_WINDOW_HEIGHT=23')
            }
        }
        if ($StoryLibrary -or $StandaloneBlorb) {
            $blorbProfile = @()
            if ($StandaloneBlorb) { $blorbProfile += '-DNEXT_STANDALONE_BLORB' }
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 @blorbProfile -c -o blorb-story.o ../../blorb-story.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Blorb reader' }
            $extraSources += 'blorb-story.o'
        }
        if ($StandaloneBlorb) {
            foreach ($unit in 'next-png','next-inflate') {
                & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_104 --constsegBANK_104 --bsssegBANK_104 -DNEXT_STANDALONE_BLORB -c -o "$unit.o" "../../$unit.c"
                if ($LASTEXITCODE -ne 0) { throw "Could not compile $unit" }
                $extraSources += "$unit.o"
            }
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_43 --constsegBANK_43 "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -c -o next-aiff.o ../../next-aiff.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile the embedded AIFF player' }
            $extraSources += 'next-aiff.o'
        }
        if ($SaveRestore) {
            $profile += '-DNEXT_SAVE_RESTORE'
            & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy --codesegBANK_42 --constsegBANK_42 -DNEXT_STANDALONE_BLORB "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -c -o next-save.o ../../next-save.c
            if ($LASTEXITCODE -ne 0) { throw 'Could not compile SD save and restore' }
            $extraSources += 'next-save.o'
        }
        & (Join-Path $toolchainPath 'bin/zcc.exe') +zxn -clib=sdcc_iy "-startup=$startup" "-zorg=$origin" "-pragma-define:REGISTER_SP=$hostStack" -pragma-define:CRT_OTERM_TERMINAL_FLAGS=9008 -create-app -subtype=nex -m -DGLULXE_TEXT_GAME @profile "-I$buildPath" "-I$glkHeaders" "-I$PSScriptRoot" -o $output ../../probe.c ../../story-memory.c ../../glulxe-operand-probe.c ../../next-glk-text.c @extraSources @resident operand-bank.o funcs-bank.o exec-bank.o
        if ($LASTEXITCODE -ne 0) { throw 'Could not link the Glulxe text game build' }
        $map = Get-Content -LiteralPath "$output.map" -Raw
        $residentEnd = [regex]::Match($map, '(?m)^__BSS_END_head\s*= \$([0-9A-F]+)')
        if (!$residentEnd.Success -or [Convert]::ToInt32($residentEnd.Groups[1].Value, 16) -ge $hostStack) {
            throw 'Glulxe resident data overlaps the host stack'
        }
        if (($CloakSampled -or $StoryLibrary -or $StandaloneBlorb) -and $hostStack - [Convert]::ToInt32($residentEnd.Groups[1].Value, 16) -lt 544) {
            throw 'This Cloak build needs 544 bytes below the host stack for z88dk startup'
        }
        Copy-Item -LiteralPath (Join-Path $upstream 'LICENSE') -Destination ../Glulxe-LICENSE.txt
        Copy-Item -LiteralPath (Join-Path $glkHeaders 'LICENSE') -Destination ../CheapGlk-LICENSE.txt
        if ($StandaloneBlorb) {
            # NEX header byte 8 declares the expanded RAM used by story and save pages.
            $nex = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath "$output.nex").Path)
            $nex[8] = 1
            [IO.File]::WriteAllBytes((Resolve-Path -LiteralPath "$output.nex").Path, $nex)
            if (!$PlayerOnly) {
                Copy-Item -LiteralPath "$cloakFolder/GAME.ULX" -Destination "$standaloneFolder/CLOAK.ULX" -Force
                [IO.File]::WriteAllBytes((Join-Path (Resolve-Path $standaloneFolder).Path 'HOOK.AY'), [byte[]]@(125, 0, 0, 3))
            }
        } elseif ($LibraryIllustrated) {
            Copy-Item -LiteralPath "$cloakFolder/GAME.ULX" -Destination "$libraryFolder/CLOAK.ULX" -Force
            [IO.File]::WriteAllBytes((Join-Path (Resolve-Path $libraryFolder).Path 'HOOK.AY'), [byte[]]@(125, 0, 0, 3))
        } elseif ($CloakIllustrated) {
            # Little-endian AY tone and envelope periods for sound resource 1.
            $cuePath = Join-Path (Resolve-Path '../cloak-illustrated').Path 'HOOK.AY'
            [IO.File]::WriteAllBytes($cuePath, [byte[]]@(125, 0, 0, 3))
            $archiveFiles = @('../cloak-illustrated/text-game.nex', '../cloak-illustrated/GAME.ULX',
                '../cloak-illustrated/FOYER.L2', '../cloak-illustrated/CLOAK.L2', '../cloak-illustrated/HANG.L2',
                '../cloak-illustrated/DROP.L2', '../cloak-illustrated/BAR.L2', $cuePath, '../../PLAY-ILLUSTRATED-CLOAK.txt',
                '../Glulxe-LICENSE.txt', '../CheapGlk-LICENSE.txt')
            $archive = '../cloak-illustrated-clairsys-ngo.zip'
            if ($CloakSampled) {
                & (Join-Path $PSScriptRoot 'generate-test-audio.ps1')
                $sampleDir = New-Item -ItemType Directory -Path '../cloak-sampled-media' -Force
                foreach ($name in 'WIND.PCM','CLACK.PCM') {
                    $inputPath = (Resolve-Path (Join-Path '../audio-test' $name)).Path
                    $source = [IO.File]::ReadAllBytes($inputPath)
                    $samples = [byte[]]::new($source.Length / 2)
                    for ($i = 0; $i -lt $samples.Length; $i++) {
                        $samples[$i] = ([int]$source[2*$i] + $source[2*$i+1]) -shr 1
                    }
                    $asset = Join-Path $sampleDir.FullName $name
                    [IO.File]::WriteAllBytes($asset, $samples)
                    $archiveFiles += $asset
                }
                $archive = '../cloak-illustrated-sampled-ngo-test.zip'
            }
            if ($NarrowFont) {
                $archive = $archive.Replace('.zip', '-64col.zip')
            }
            Compress-Archive -LiteralPath $archiveFiles -DestinationPath $archive -Force
        } elseif ($CloakProbe) {
            Compress-Archive -LiteralPath ../cloak-zilf/text-game.nex, ../cloak-zilf/GAME.ULX, ../../PLAY-CLOAK-ON-NGO.txt, ../Glulxe-LICENSE.txt, ../CheapGlk-LICENSE.txt -DestinationPath ../cloak-ngo-test.zip -Force
        } elseif ($PictureProbe) {
            Compress-Archive -LiteralPath ../pictures/text-game.nex, ../pictures/GAME.ULX, ../pictures/FOYER.L2, ../pictures/CLOAK.L2, ../../PLAY-PICTURES-ON-NGO.txt, ../Glulxe-LICENSE.txt, ../CheapGlk-LICENSE.txt -DestinationPath ../cloak-pictures-ngo-test.zip -Force
        } elseif (!$StoryLibrary) {
            Compress-Archive -LiteralPath ../text-game.nex, ../GAME.ULX, ../../PLAY-ON-NGO.txt, ../Glulxe-LICENSE.txt, ../CheapGlk-LICENSE.txt -DestinationPath ../dark-beacon-ngo-test.zip -Force
        }
    }
} finally {
    Pop-Location
    $env:Path = $originalPath
    $env:ZCCCFG = $originalConfig
}
