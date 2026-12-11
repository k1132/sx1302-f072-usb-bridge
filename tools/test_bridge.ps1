# 桥固件 USB 协议自测（不依赖树莓派，Windows 直接跑）
# 用法：pwsh -File test_bridge.ps1 -Port COM27
param(
    [string]$Port = 'COM27',
    [int]$Baud   = 115200
)

$sp = New-Object System.IO.Ports.SerialPort($Port, $Baud, 'None', 8, 'One')
$sp.ReadTimeout  = 800
$sp.WriteTimeout = 800
$sp.DtrEnable    = $false
$sp.RtsEnable    = $false
$sp.Open()
Start-Sleep -Milliseconds 100

function Exchange {
    param([byte[]]$Frame, [int]$ExpectLen, [int]$TimeoutMs = 800)

    $sp.DiscardInBuffer()
    $sp.Write($Frame, 0, $Frame.Length)

    $buf = New-Object byte[] 8192
    $n   = 0
    $deadline = (Get-Date).AddMilliseconds($TimeoutMs)

    while ($n -lt $ExpectLen -and (Get-Date) -lt $deadline) {
        try { $n += $sp.Read($buf, $n, $ExpectLen - $n) } catch { break }
    }
    if ($n -eq 0) { return @() }
    return $buf[0..($n - 1)]
}

function Hex($bytes) { if (-not $bytes) { return '<空>' } ($bytes | ForEach-Object { $_.ToString('X2') }) -join ' ' }

$results = @()

# ---------------------------------------------------------------- 1) PING
Write-Host "`n[1] PING" -ForegroundColor Cyan
$r = Exchange -Frame ([byte[]](0xA5, 0x00, 0x00, 0x00)) -ExpectLen 25
$ok = ($r.Count -ge 25) -and ($r[0] -eq 0xA5) -and ($r[1] -eq 0) -and ($r[2] -eq 21) -and ($r[3] -eq 0x40)
$ver = if ($r.Count -ge 25) { -join ($r[16..24] | ForEach-Object { [char]$_ }) } else { '' }
Write-Host ("  收到 {0} 字节: {1}" -f $r.Count, (Hex $r))
Write-Host ("  size={0} order=0x{1:X2} version='{2}' -> {3}" -f (($r[1] -shl 8) + $r[2]), $r[3], $ver, $(if ($ok) { 'PASS' } else { 'FAIL' })) -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' })
$results += [pscustomobject]@{ Test = 'PING'; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Detail = "version=$ver" }

# ------------------------------------------------------ 2) GET_STATUS
Write-Host "`n[2] GET_STATUS" -ForegroundColor Cyan
$r = Exchange -Frame ([byte[]](0xA6, 0x00, 0x00, 0x01)) -ExpectLen 10
$ok = ($r.Count -ge 10) -and ($r[0] -eq 0xA6) -and ($r[2] -eq 6) -and ($r[3] -eq 0x41)
# 注意：PowerShell 里 [byte] 做 -shl 24 会溢出成负数，必须先转 [long]
$tick = if ($r.Count -ge 10) { [long]$r[4] * 16777216 + [long]$r[5] * 65536 + [long]$r[6] * 256 + [long]$r[7] } else { 0 }
$temp = if ($r.Count -ge 10) { [int]$r[8] * 256 + [int]$r[9] } else { 0 }
Write-Host ("  收到 {0} 字节: {1}" -f $r.Count, (Hex $r))
Write-Host ("  tick={0} ms, temp=0x{1:X4} -> {2}" -f $tick, $temp, $(if ($ok) { 'PASS' } else { 'FAIL' })) -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' })
$results += [pscustomobject]@{ Test = 'GET_STATUS'; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Detail = "tick=${tick}ms" }

# --------------------------------------------- 3) WRITE_GPIO: POWER_EN=1
Write-Host "`n[3] WRITE_GPIO  PA1(POWER_EN) = 1" -ForegroundColor Cyan
$r = Exchange -Frame ([byte[]](0xA7, 0x00, 0x03, 0x04, 0x00, 0x01, 0x01)) -ExpectLen 5
$ok = ($r.Count -ge 5) -and ($r[3] -eq 0x44) -and ($r[4] -eq 0)
Write-Host ("  收到 {0} 字节: {1}  status={2} -> {3}" -f $r.Count, (Hex $r), $(if ($r.Count -ge 5) { $r[4] } else { '?' }), $(if ($ok) { 'PASS' } else { 'FAIL' })) -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' })
$results += [pscustomobject]@{ Test = 'WRITE_GPIO'; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Detail = 'POWER_EN=1' }
Start-Sleep -Milliseconds 300

# ------------------------------- 4) MULTIPLE_SPI: 读 SX1302 版本寄存器 0x5606
# 帧: [id][size][order=0x05] + [idx][type=0x01][target][size_hi][size_lo][mux][addr_hi][addr_lo][dummy...]
#     size 字段 = 4(idx/type/target/size_hi?) 不算，实际 = 4 + N_data（N_data 为线上字节数）
# ACK: [id][size][0x45] + [idx][type][status][len_hi][len_lo][data...]，data 前 4 字节是 mux/addr/dummy 回声
Write-Host "`n[4] MULTIPLE_SPI  读 SX1302 版本寄存器 0x5606（期望 0x10）" -ForegroundColor Cyan
$frame = [byte[]](0xA8, 0x00, 0x0A, 0x05,   0x00, 0x01, 0x00, 0x00, 0x05,   0x00, 0x56, 0x06, 0x00, 0x00)
$r = Exchange -Frame $frame -ExpectLen 14
Write-Host ("  收到 {0} 字节: {1}" -f $r.Count, (Hex $r))
if (($r.Count -eq 14) -and ($r[3] -eq 0x45)) {
    $status = $r[6]
    $len    = [int]$r[7] * 256 + [int]$r[8]
    $data   = $r[9..13]
    $verByte = $data[$len - 1]          # 前 4 字节是回声，最后一个才是真实寄存器值
    $ok = ($status -eq 0) -and ($len -eq 5) -and ($verByte -eq 0x10)
    Write-Host ("  spi status={0} len={1} data={2} -> chip version 0x{3:X2} {4}" -f $status, $len, (Hex $data), $verByte, $(if ($ok) { 'PASS' } else { 'FAIL' })) -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' })
    $results += [pscustomobject]@{ Test = 'SPI READ 0x5606'; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Detail = ('v=0x{0:X2}' -f $verByte) }
} else {
    Write-Host "  应答长度/命令号不符 -> FAIL" -ForegroundColor Red
    $results += [pscustomobject]@{ Test = 'SPI READ 0x5606'; Result = 'FAIL'; Detail = "got $($r.Count)B" }
}

# -------------------- 5) MULTIPLE_SPI: 4 字节突发读 0x5600（验证多字节与地址自增）
Write-Host "`n[5] MULTIPLE_SPI  突发读 0x5600 起 4 字节" -ForegroundColor Cyan
$frame = [byte[]](0xA9, 0x00, 0x0D, 0x05,   0x00, 0x01, 0x00, 0x00, 0x08,   0x00, 0x56, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00)
$r = Exchange -Frame $frame -ExpectLen 17
Write-Host ("  收到 {0} 字节: {1}" -f $r.Count, (Hex $r))
if (($r.Count -eq 17) -and ($r[3] -eq 0x45)) {
    $status = $r[6]
    $len    = [int]$r[7] * 256 + [int]$r[8]
    $data   = $r[9..16]
    $ok = ($status -eq 0) -and ($len -eq 8)
    Write-Host ("  spi status={0} len={1} 4 字节={2} -> {3}" -f $status, $len, (Hex $data[4..7]), $(if ($ok) { 'PASS' } else { 'FAIL' })) -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' })
    $results += [pscustomobject]@{ Test = 'SPI BURST 0x5600'; Result = $(if ($ok) { 'PASS' } else { 'FAIL' }); Detail = (Hex $data[4..7]) }
} else {
    Write-Host "  应答长度/命令号不符 -> FAIL" -ForegroundColor Red
    $results += [pscustomobject]@{ Test = 'SPI BURST 0x5600'; Result = 'FAIL'; Detail = "got $($r.Count)B" }
}

$sp.Close()

Write-Host "`n================ 汇总 ================" -ForegroundColor Yellow
$results | Format-Table -AutoSize