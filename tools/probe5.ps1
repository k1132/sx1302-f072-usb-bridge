# probe5.ps1 —— 更硬的验收：RMW 路径 / 100 次读稳定性 / 64 字节突发 / 主机复位脉冲序列
# 铁律：每一帧的 总字节数 必须严格等于 4 + 头部声明的 size，ACK 也一样。
param([string]$Port = 'COM27')

$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.ReadTimeout = 1500
$sp.WriteTimeout = 1500
$sp.Open()
Start-Sleep -Milliseconds 100
$sp.DiscardInBuffer()

function TxRx([byte[]]$f, [int]$n) {
    $sp.DiscardInBuffer()
    $sp.Write($f, 0, $f.Length)
    $b = New-Object System.Collections.Generic.List[byte]
    $dl = [DateTime]::Now.AddMilliseconds(1200)
    while ($b.Count -lt $n -and [DateTime]::Now -lt $dl) {
        try { $x = $sp.ReadByte(); if ($x -ge 0) { $b.Add([byte]$x) } } catch { break }
    }
    return ,$b.ToArray()
}
function Hex([byte[]]$a) { ($a | ForEach-Object { $_.ToString('X2') }) -join ' ' }

$pass = 0; $fail = 0

# ---------------------------------------------------------------- [1] RMW
Write-Host "`n[1] RMW 路径（mask=0x00 写回原值，不改变寄存器）"
# 请求: 头4 + payload6 = 10；ACK: 头4 + payload5 = 9
$f = [byte[]](0x71, 0x00, 0x06, 0x05, 0x00, 0x02, 0x56, 0x06, 0x00, 0x00)
$r = TxRx $f 9
Write-Host ("    应答: {0}" -f (Hex $r))
if ($r.Length -eq 9 -and $r[6] -eq 0 -and $r[7] -eq 0x10 -and $r[8] -eq 0x10) {
    Write-Host "    -> PASS  status=0 before=0x10 after=0x10"; $pass++
} else { Write-Host "    -> FAIL"; $fail++ }

# ---------------------------------------------------- [2] 100 次读稳定性
Write-Host "`n[2] 连续 100 次读 0x5606（6 MHz 稳定性）"
$bad = 0
for ($i = 1; $i -le 100; $i++) {
    $id = [byte](0x10 + ($i % 0x30))
    $f = [byte[]]($id, 0x00, 0x0A, 0x05, 0x00,0x01,0x00, 0x00,0x05, 0x00,0x56,0x06, 0x00,0x00)
    $r = TxRx $f 14
    if ($r.Length -ne 14 -or $r[6] -ne 0 -or $r[13] -ne 0x10) { $bad++ }
}
if ($bad -eq 0) { Write-Host "    -> PASS  100/100 全部返回 0x10"; $pass++ }
else { Write-Host "    -> FAIL  $bad/100 次异常"; $fail++ }

# -------------------------------------------------------- [3] 64 字节突发
Write-Host "`n[3] 64 字节突发读 0x5600"
# 请求 payload = 5 + 64 = 69 = 0x45；总长 73
$f = New-Object System.Collections.Generic.List[byte]
$f.AddRange([byte[]](0x72, 0x00, 0x45, 0x05))     # 头
$f.AddRange([byte[]](0x00, 0x01, 0x00, 0x00, 0x40)) # idx/type/target/size=64
$f.Add([byte]0x00); $f.Add([byte]0x56); $f.Add([byte]0x00)  # mux + addr
for ($i = 0; $i -lt 61; $i++) { $f.Add([byte]0x00) }
$r = TxRx $f.ToArray() 73
if ($r.Length -eq 73) {
    $data = $r[9..72]
    $nz = ($data | Where-Object { $_ -ne 0x00 }).Count
    Write-Host ("    -> status={0} len={1} 非零 {2} 个" -f $r[6], (($r[7] -shl 8) -bor $r[8]), $nz)
    Write-Host ("       前 16 字节: {0}" -f (Hex ($data[0..15])))
    # 突发读的前 3 字节是 echo，第 4 字节是哑元，所以 0x5600 的值在 data[4]，
    # 0x5606 就是 data[4+6] = data[10]
    Write-Host ("       偏移 10 (=0x5606) = 0x{0}" -f $data[10].ToString('X2'))
    if ($r[6] -eq 0 -and $data[10] -eq 0x10) { Write-Host "    -> PASS"; $pass++ }
    else { Write-Host "    -> FAIL"; $fail++ }
} else { Write-Host ("    -> FAIL 只收到 {0} 字节（应为 73）" -f $r.Length); $fail++ }

# --------------------------------------------------- [4] 主机复位脉冲序列
Write-Host "`n[4] 模拟主机复位脉冲（PA2: 1 -> 0），再读版本"
$r = TxRx ([byte[]](0x73,0x00,0x03,0x04,0x00,0x02,0x01)) 5
$okPulse = ($r.Length -eq 5 -and $r[4] -eq 0)
Write-Host ("    RESET->1  ack={0}" -f (Hex $r))
Start-Sleep -Milliseconds 30
$r = TxRx ([byte[]](0x74,0x00,0x03,0x04,0x00,0x02,0x00)) 5
$okPulse = $okPulse -and ($r.Length -eq 5 -and $r[4] -eq 0)
Write-Host ("    RESET->0  ack={0}" -f (Hex $r))
Start-Sleep -Milliseconds 150
$f = [byte[]](0x75, 0x00, 0x0A, 0x05, 0x00,0x01,0x00, 0x00,0x05, 0x00,0x56,0x06, 0x00,0x00)
$r = TxRx $f 14
if ($okPulse -and $r.Length -eq 14 -and $r[13] -eq 0x10) {
    Write-Host ("    -> PASS  复位后版本仍为 0x10, data={0}" -f (Hex ($r[9..13]))); $pass++
} else { Write-Host ("    -> FAIL  应答 {0}" -f (Hex $r)); $fail++ }

Write-Host "`n================ 汇总 ================"
Write-Host ("PASS {0}    FAIL {1}" -f $pass, $fail)
$sp.Close(); $sp.Dispose()