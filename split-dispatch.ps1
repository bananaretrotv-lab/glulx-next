param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$TextGame,
    [switch]$CloakProbe,
    [switch]$CloakIllustrated,
    [switch]$SaveRestore,
    [string]$ResidentHandlers,
    [string]$OverlayHandlers
)

$ErrorActionPreference = 'Stop'
$code = (Get-Content -LiteralPath $Source -Raw).Replace("`r`n", "`n")
function Take-Section([string]$Start, [string]$End) {
    $first = $code.IndexOf($Start, [StringComparison]::Ordinal)
    if ($first -lt 0) { throw "Dispatcher marker missing: $Start" }
    $last = $code.IndexOf($End, $first + $Start.Length, [StringComparison]::Ordinal)
    if ($last -lt 0) { throw "Dispatcher marker missing after ${Start}: $End" }
    $code.Substring($first, $last - $first)
}

$groups = @(
    @{ Name = 'arithmetic'; Start = 'op_nop'; End = 'op_jump'; Locals = 'glui32 value, val0, val1; glsi32 vals0, vals1;' },
    @{ Name = 'control'; Start = 'op_jump'; End = 'op_copy'; Locals = 'glui32 value, val0, val1; glsi32 vals0, vals1; glui32 *arglist;' },
    @{ Name = 'memory'; Start = 'op_copy'; End = 'op_stkcount'; Locals = 'glui32 value, val0, val1; glsi32 vals0;' },
    @{ Name = 'stack'; Start = 'op_stkcount'; End = 'op_streamchar'; Locals = 'glui32 value, addr, val0, val1; glsi32 ix, vals0, vals1;' },
    @{ Name = 'output'; Start = 'op_streamchar'; End = 'default'; Locals = 'glui32 value; glsi32 vals0;' },
    @{ Name = 'system'; Start = 'op_gestalt'; End = 'op_random'; Locals = 'glui32 value, val0, val1; glui32 *arglist; glui32 arglistfix[3];' },
    @{ Name = 'state'; Start = 'op_random'; End = 'op_linearsearch'; Locals = 'glui32 value, val0, val1; glsi32 vals0;' },
    @{ Name = 'search_heap'; Start = 'op_linearsearch'; End = 'float'; Locals = 'glui32 value, addr;' }
)

$handlers = @()
$routes = @()
$allCases = @()
$residentCode = @()
$overlayCode = @()
if ($TextGame) {
    $groups = @(
        @{ Name = 'branch'; Start = 'op_jump'; End = 'op_jlt'; Locals = 'glui32 value;' },
        @{ Name = 'copy'; Start = 'op_copy'; End = 'op_copys'; Locals = 'glui32 value;' },
        @{ Name = 'array'; Start = 'op_aloadb'; End = 'op_aloadbit'; Locals = 'glui32 value, val0;' },
        @{ Name = 'output'; Start = 'op_streamstr'; End = 'default'; Locals = '' },
        @{ Name = 'io'; Start = 'op_setiosys'; End = 'op_random'; Locals = 'glui32 value, val0; glui32 *arglist;' },
        @{ Name = 'quit'; Start = 'op_quit'; End = 'op_linearsearch'; Locals = '' }
    )
    if ($CloakProbe) {
        if (!$ResidentHandlers -or !$OverlayHandlers) { throw 'Cloak profile requires resident and banked handlers outputs' }
        $groups = @($groups | Where-Object { $_.Name -notin @('array', 'branch', 'copy') })
        $groups += @(
            @{ Name = 'call'; Start = 'op_callf'; End = 'op_getmemsize'; Locals = 'glui32 arglistfix[3];' },
            @{ Name = 'control'; Start = 'op_jump'; End = 'op_copy'; Locals = 'glui32 value, val0, val1; glsi32 vals0, vals1; glui32 *arglist;' },
            @{ Name = 'copy'; Start = 'op_copy'; End = 'op_aload'; Locals = 'glui32 value, val0;' },
            @{ Name = 'stack'; Start = 'op_stkcount'; End = 'op_streamchar'; Locals = 'glui32 value, addr, val0, val1; glsi32 ix, vals0, vals1;' },
            @{ Name = 'memblock'; Start = 'op_mzero'; End = 'op_malloc'; Locals = 'glui32 addr, value;' },
            @{ Name = 'character'; Start = 'op_streamchar'; End = 'op_streamunichar'; Locals = 'glui32 value;' },
            @{ Name = 'number'; Start = 'op_streamnum'; End = 'op_streamstr'; Locals = 'glsi32 vals0;' },
            @{ Name = 'undo'; Start = 'op_saveundo'; End = 'op_quit'; Locals = '' },
            @{ Name = 'arithmetic'; Start = 'op_nop'; End = 'op_jump'; Locals = 'glui32 value, val0, val1; glsi32 vals0, vals1;' },
            @{ Name = 'array'; Start = 'op_aload'; End = 'op_stkcount'; Locals = 'glui32 value, val0, val1; glsi32 vals0;' },
            @{ Name = 'search'; Start = 'op_linearsearch'; End = 'op_mzero'; Locals = 'glui32 value;' }
            @{ Name = 'random'; Start = 'op_random'; End = 'op_verify'; Locals = 'glui32 value; glsi32 vals0;' }
        )
    }
}
foreach ($group in $groups) {
    $endMarker = switch ($group.End) {
        'default' { '      default:' }
        'float' { '#ifdef FLOAT_SUPPORT' }
        default { "      case $($group.End):" }
    }
    $body = Take-Section "      case $($group.Start):" $endMarker
    if ($CloakProbe -and $group.Name -eq 'io') {
        $body = (Take-Section '      case op_getiosys:' '      case op_setiosys:') + $body
        $group.Locals = 'glui32 value, val0, val1; glui32 *arglist;'
        if ($CloakIllustrated) {
            $body = $body.Replace('        val0 = perform_glk(inst[0].value, value, arglist);', @'
        /* Present the completed grid when the story selects the main window. */
        if (inst[0].value == 0x2f && value == 1 && arglist[0] == 1) {
            cloak_status_refresh();
        }
        val0 = perform_glk(inst[0].value, value, arglist);
'@)
        }
        if ($SaveRestore) {
            $body = @'
      case op_gestalt:
        store_operand(inst[2].desttype, inst[2].value,
          inst[0].value == 3 || inst[0].value == 12);
        break;
      case op_hasundo:
        store_operand(inst[0].desttype, inst[0].value, next_state_transfer(0, NEXT_HAS_UNDO));
        break;
      case op_discardundo:
        next_state_transfer(0, NEXT_DISCARD_UNDO);
        break;
'@ + "`n" + $body
        }
    }
    $caseLines = @([regex]::Matches($body, '(?m)^      case (op_\w+):') | ForEach-Object { $_.Value })
    if ($caseLines.Count -eq 0) { throw "Empty opcode group: $($group.Name)" }
    $allCases += $caseLines
    $name = $group.Name
    if ($name -eq 'undo') {
        if ($SaveRestore) { $allCases = @($allCases | Where-Object { $_ -notin $caseLines }); continue }
        # The prototype has no undo snapshots. Report failure to the story.
        $body = @'
      case op_saveundo:
      case op_restoreundo:
      case op_hasundo:
        store_operand(inst[0].desttype, inst[0].value, 1);
        break;
      case op_discardundo:
        break;
'@
    }
    $body = $body -replace 'done_executing = TRUE;\s*(?:break;)?', 'return TRUE;'
    if ($name -eq 'state') {
        # A successful restore resumes the saved call with the 32-bit value -1.
        $body = $body.Replace('value = -1;', 'value = 0xffffffffUL;')
    }
    if ($name -eq 'random') {
        $body = $body.Replace('glulx_random()', 'next_random()').Replace('glulx_setrandom(inst[0].value);', 'random_state = inst[0].value;')
        $overlayCode += @'
static glui32 random_state;

static glui32 next_random(void)
{
    if (!random_state) {
        const volatile unsigned char *frames = (const volatile unsigned char *)0x5c78;
        random_state = 0x9e3779b9UL ^ ((glui32)frames[1] << 8) ^ frames[0];
    }
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
'@
    }
    $isOverlay = ($CloakProbe -and $name -in @('arithmetic', 'array', 'search', 'random', 'memblock')) -or
        ($CloakIllustrated -and $name -in @('io', 'stack')) -or ($SaveRestore -and $name -eq 'number')
    if ($isOverlay) {
        $body = $body.Replace('store_operand(', 'cloak_store_operand(')
    }
    $handler = @"
int execute_$name(glui32 opcode, oparg_t *inst)
{
  $($group.Locals)
  switch (opcode) {
$body
      default:
        fatal_error_i("Executed unknown opcode.", opcode);
  }
  return FALSE;
}

"@
    if ($isOverlay) {
        $overlayCode += $handler
        $handlers += "extern int execute_$name(glui32 opcode, oparg_t *inst);"
        $dispatch = "cloak_execute_overlay(execute_$name, opcode, inst)"
    } elseif ($CloakProbe -and $name -in @('io', 'call', 'control', 'copy', 'stack', 'memblock', 'character', 'number')) {
        $residentCode += $handler
        $handlers += "extern int execute_$name(glui32 opcode, oparg_t *inst);"
        $dispatch = "execute_$name(opcode, inst)"
    } else {
        $handlers += "static $handler"
        $dispatch = "execute_$name(opcode, inst)"
    }
    $routes += ($caseLines -join "`n") + "`n        done_executing = $dispatch;`n        break;"
}

if ($SaveRestore) {
    $handlers += @'
#include "next-state.h"
'@
    $routes += @'
      case op_save:
        push_callstub(inst[1].desttype, inst[1].value);
        pop_callstub(next_state_transfer(inst[0].value, NEXT_SAVE));
        break;
      case op_saveundo:
        push_callstub(inst[0].desttype, inst[0].value);
        pop_callstub(next_state_transfer(0, NEXT_SAVE_UNDO));
        break;
      case op_restore:
      case op_restoreundo: {
        uint8_t disk = opcode == op_restore;
        if (!next_state_transfer(disk ? inst[0].value : 0, disk ? NEXT_RESTORE : NEXT_RESTORE_UNDO)) {
          pop_callstub(0xffffffffUL);
        } else {
          store_operand(inst[disk].desttype, inst[disk].value, 1);
        }
        break;
      }
      case op_restart: {
        glui32 entry = next_state_transfer(0, NEXT_RESTART);
        pc = prevpc = stackptr = frameptr = localsbase = valstackbase = 0;
        stream_set_iosys(0, 0);
        enter_function(entry, 0, NULL);
        break;
      }
'@
}

$integerBody = Take-Section '      case op_nop:' '#ifdef FLOAT_SUPPORT'
$expected = @([regex]::Matches($integerBody, '(?m)^      case (op_\w+):') | ForEach-Object { $_.Value })
if (!$TextGame -and ($expected -join "`n") -cne ($allCases -join "`n")) { throw 'Integer opcode coverage differs from upstream' }

$includes = Take-Section '/* exec.c:' '#ifdef FLOAT_SUPPORT'
if ($CloakProbe) {
    Set-Content -LiteralPath $ResidentHandlers -Encoding ascii -Value ($includes + ($residentCode -join "`n"))
    $storeWrapper = "extern void cloak_store_operand(glui32 desttype, glui32 destaddr, glui32 value);`n"
    if ($CloakIllustrated) { $storeWrapper += "extern void cloak_status_refresh(void);`n" }
    if ($SaveRestore) { $storeWrapper += "#include `"next-state.h`"`n" }
    Set-Content -LiteralPath $OverlayHandlers -Encoding ascii -Value ($includes + $storeWrapper + ($overlayCode -join "`n"))
    $includes += "extern int cloak_execute_overlay(int (*handler)(glui32, oparg_t *), glui32 opcode, oparg_t *inst);`n"
}
$loop = Take-Section '  while (!done_executing) {' '    /* Perform the opcode.'
$handlersText = $handlers -join "`n"
$routesText = $routes -join "`n"
$loopSignature = 'void execute_loop(void)'
$frameCheck = ''
$entryPoints = ''
if ($CloakProbe) {
    $loopSignature = 'static void run_loop(glui32 return_frame)'
    $frameCheck = @'
    if (frameptr == return_frame) {
        return;
    }
'@
    $entryPoints = @'
void execute_loop(void)
{
    run_loop(0xffffffffUL);
}

void execute_loop_to_frame(glui32 caller)
{
    run_loop(caller);
}
'@
}
Set-Content -LiteralPath $Destination -Encoding ascii -Value @"
$includes
/* Generated from Glulxe 0.6.1's integer cases for the Next compile. */
$handlersText
$loopSignature
{
  int done_executing = FALSE;
  glui32 opcode;
  const operandlist_t *oplist;
  oparg_t inst[MAX_OPERANDS];
$loop
    switch (opcode) {
$routesText
      default:
        fatal_error_i("Executed unknown opcode.", opcode);
    }
$frameCheck
  }
#if VM_DEBUGGER
  debugger_handle_quit();
#endif
}
$entryPoints
"@
