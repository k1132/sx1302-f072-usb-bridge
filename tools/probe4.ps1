# probe4.ps1 —— 试不同 RESET / POWER_EN 电平下读 SX1302 版本寄存器
param([string]$Port = 'COM27')

$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.ReadTimeout = 1200
$sp.WriteTimeout = 1200
$sp.Open()
Start-Sleep -Milliseconds 100
$sp.DiscardInBuffer()

function TxRx([byte[]]$frame, [int]$expect, [string]$label) {
    $sp.DiscardInBuffer()
    $sp.Write($frame, 0, $frame.Length)
    $buf = New-Object System.Collections.Generic.List[byte]
    $deadline = [DateTime]::Now.AddMilliseconds(900)
    while ($buf.Count -lt $expect -and [DateTime]::Now -lt $deadline) {
        try { $b = $sp.ReadByte(); if ($b -ge 0) { $buf.Add([byte]$b) } } catch { break }
    }
    $hex = ($buf | ForEach-Object { $_.ToString('X2') }) -join ' '
    Write-Host ("{0,-30} {1}" -f $label, $hex)
    return ,$buf.ToArray()
}

function WriteGpio([byte]$port, [byte]$pin, [byte]$state, [byte]$id) {
    $f = [byte[]]($id, 0x00, 0x03, 0x04, $port, $pin, $state)
    $r = TxRx $f 5 ("  WRITE_GPIO port=$port pin=$pin state=$state")
    if ($r.Length -ge 5) { Write-Host ("    -> ack status={0}" -f $r[4]) }
}

function ReadVer([byte]$id, [string]$tag) {
    $f = [byte[]]($id, 0x00, 0x0A, 0x05, 0x00,0x01,0x00, 0x00,0x05, 0x00,0x56,0x06, 0x00,0x00)
    $r = TxRx $f 14 ("  READ 0x5606 [$tag]")
    if ($r.Length -ge 14) {
        $data = ($r[9..13] | ForEach-Object { $_.ToString('X2') }) -join ' '
        Write-Host ("    -> status={0} data={1}  ver=0x{2}" -f $r[6], $data, $r[13].ToString('X2'))
    } else { Write-Host "    -> 应答不完整" }
    Start-Sleep -Milliseconds 80
}

Write-Host "`n--- 基线（RESET=高, POWER_EN=高）---"
WriteGpio 0 2 1 0x21
WriteGpio 0 1 1 0x22
ReadVer 0x31 'baseline'

Write-Host "`n--- RESET 拉低（若是反相，此时应释放）---"
WriteGpio 0 2 0 0x23
Start-Sleep -Milliseconds 50
ReadVer 0x32 'RESET=0'

Write-Host "`n--- RESET 回高 + POWER_EN 拉低 ---"
WriteGpio 0 2 1 0x24
WriteGpio 0 1 0 0x25
Start-Sleep -Milliseconds 50
ReadVer 0x33 'PWREN=0'

Write-Host "`n--- POWER_EN 回高，等 300ms 让模块上电稳定 ---"
WriteGpio 0 1 1 0x26
Start-Sleep -Milliseconds 300
ReadVer 0x34 'PWREN=1 300ms'

Write-Host "`n--- 再给 RESET 打一个低脉冲（100ms）再释放 ---"
WriteGpio 0 2 0 0x27
Start-Sleep -Milliseconds 100
WriteGpio 0 2 1 0x28
Start-Sleep -Milliseconds 200
ReadVer 0x35 'after reset pulse'

$sp.Close(); $sp.Dispose()