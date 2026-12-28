# Parchea la libreria TensorFlowLite_ESP32 1.0.0 para que compile con el core
# esp32 3.x (ESP-IDF 5 / GCC 14). Es idempotente: se puede ejecutar varias veces.
#
#   1. third_party/flatbuffers/stl_emulation.h: 'count_' era const pero el
#      operator= lo asignaba (GCC 14 lo rechaza) y faltaba 'return *this'.
#   2. tensorflow/lite/micro/compatibility.h: TF_LITE_REMOVE_VIRTUAL_DELETE
#      declaraba 'operator delete' privado y GCC 14 exige que sea accesible
#      para 'new (buffer) T()'. Se declara publico (sigue sin hacer nada).
#   3. src/screen y src/bus (drivers LCD del ejemplo ESP-EYE) no compilan con
#      IDF 5 y no se usan: se mueven a extras/ (Arduino no compila esa carpeta).
#
# Uso:  powershell -ExecutionPolicy Bypass -File tools\patch_tflite_lib.ps1
param(
  [string]$LibDir = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Arduino\libraries\TensorFlowLite_ESP32')
)

if (-not (Test-Path $LibDir)) {
  Write-Error "No se encuentra la libreria en '$LibDir'. Instala TensorFlowLite_ESP32 1.0.0 desde el Library Manager o pasa -LibDir."
  exit 1
}

# --- 1. flatbuffers span -----------------------------------------------------
$hdr = Join-Path $LibDir 'src\third_party\flatbuffers\stl_emulation.h'
$txt = Get-Content $hdr -Raw
$changed = $false
if ($txt -match '  const size_type count_;') {
  $txt = $txt -replace '  const size_type count_;', '  size_type count_;  // PATCH: era const (no compila con GCC 14 / core esp32 3.x)'
  $changed = $true
}
if ($txt -match "    count_ = other\.count_;\r?\n  \}") {
  $txt = $txt -replace "    count_ = other\.count_;(\r?\n)  \}", "    count_ = other.count_;`$1    return *this;  // PATCH: faltaba el return`$1  }"
  $changed = $true
}
if ($changed) {
  Set-Content $hdr $txt -Encoding UTF8 -NoNewline
  Write-Host "[ok] stl_emulation.h parcheado"
} else {
  Write-Host "[ok] stl_emulation.h ya estaba parcheado"
}

# --- 2. compatibility.h: operator delete accesible ---------------------------
$cmp = Join-Path $LibDir 'src\tensorflow\lite\micro\compatibility.h'
$ctx = Get-Content $cmp -Raw
$oldMacro = "#define TF_LITE_REMOVE_VIRTUAL_DELETE \`n  void operator delete(void* p) {}"
$newMacro = "#define TF_LITE_REMOVE_VIRTUAL_DELETE \`n public: /* PATCH GCC 14 */          \`n  void operator delete(void* p) {}"
if ($ctx.Contains($oldMacro)) {
  Set-Content $cmp ($ctx.Replace($oldMacro, $newMacro)) -Encoding ASCII -NoNewline
  Write-Host "[ok] compatibility.h parcheado"
} elseif ($ctx.Contains("PATCH GCC 14") -or $ctx.Contains("public:")) {
  Write-Host "[ok] compatibility.h ya estaba parcheado"
} else {
  Write-Warning "compatibility.h: no se encontro la macro esperada; revisa a mano"
}

# --- 3. mover src/screen y src/bus -------------------------------------------
$extras = Join-Path $LibDir 'extras\unused_src'
New-Item -ItemType Directory -Force $extras | Out-Null
foreach ($d in 'screen', 'bus') {
  $src = Join-Path $LibDir "src\$d"
  if (Test-Path $src) {
    Move-Item $src (Join-Path $extras $d) -Force
    Write-Host "[ok] src\$d movido a extras\unused_src\$d"
  } else {
    Write-Host "[ok] src\$d ya no esta en src"
  }
}
Write-Host "Listo. Vuelve a compilar el sketch."
