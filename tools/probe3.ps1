# probe3.ps1 —— MISO 花样探测：把 SPI 读操作里的哑元字节换成非零花样，
# 观察 MISO 上回来的字节，用于区分「MISO 恒低」/「MISO 与 MOSI 短接」/「MISO 被拉高」
param([string]$Port = 'COM27')

$ErrorActionPreference = 'Stop'
$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.ReadTimeout = 1500
$sp.WriteTimeout = 1500
$sp.Open()
Start-Sleep -Milliseconds 100
$sp.DiscardInBuffer()

function SendFrame([byte[]]$frame, [int]$expectLen, [string]$label) {
    $sp.DiscardInBuffer()
    $sp.Write($frame, 0, $frame.Length)
    $buf = New-Object System.Collections.Generic.List[byte]
    $deadline = [DateTime]::Now.AddMilliseconds(1200)
    while ($buf.Count -lt $expectLen -and [DateTime]::Now -lt $deadline) {
        try {
            $b = $sp.ReadByte()
            if ($b -ge 0) { $buf.Add([byte]$b) }
        } catch { break }
    }
    $hex = ($buf | ForEach-Object { $_.ToString('X2') }) -join ' '
    Write-Host ("{0,-28} 收到 {1,2} 字节: {2}" -f $label, $buf.Count, $hex)
    return ,$buf.ToArray()
}

# ---- 基线：PING ----
$ping = SendFrame ([byte[]](0xB1,0x00,0x00,0x00)) 25 'PING'

# ---- 三次花样读，目标地址都是 0x5606，只是末尾两个哑元换成不同花样 ----
# 帧结构: [id][size_hi][size_lo][order] + [00 index][01 type][00 target][00 05 size][00 56 06 <d1> <d2>]
$variants = @(
    @{ d1 = 0xA5; d2 = 0x5A; name = 'dummy A5 5A' },
    @{ d1 = 0x3C; d2 = 0xC3; name = 'dummy 3C C3' },
    @{ d1 = 0xFF; d2 = 0x00; name = 'dummy FF 00' }
)

$i = 0
foreach ($v in $variants) {
    $i++
    $fid = [byte](0xC0 + $i)
    $frame = [byte[]]($fid, 0x00, 0x0A, 0x05,
                      0x00, 0x01, 0x00, 0x00, 0x05, 0x00, 0x56, 0x06, [byte]$v.d1, [byte]$v.d2)
    $r = SendFrame $frame 14 $v.name
    if ($r.Length -ge 14) {
        $data = $r[9..13]
        $dhex = ($data | ForEach-Object { $_.ToString('X2') }) -join ' '
        Write-Host ("    -> status={0} len={1} data={2}" -f $r[6], (($r[7] -shl 8) -bor $r[8]), $dhex)
    } else {
        Write-Host "    -> 应答不完整"
    }
    Start-Sleep -Milliseconds 120
}

$sp.Close()
$sp.Dispose()
Write-Host "`n判读方法："
Write-Host "  数据里出现 A5/5A、3C/C3 等花样 -> MISO 与 MOSI 短接（或 MISO 拿到了 MOSI 的信号）"
Write-Host "  数据全 00 且与哑元无关       -> MISO 被钳在低电平"
Write-Host "  数据全 FF                    -> MISO 被拉高（多半是上拉而 SX1302 没驱动）"