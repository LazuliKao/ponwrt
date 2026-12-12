# HM2004-DU 串口抓取脚本
# 用法: pwsh -File E:\H3C\serial_capture.ps1 [-Port COM9] [-Baud 115200] [-Seconds 120]
# 输出: 控制台实时打印 + 落盘 E:\H3C\logs\uart-<时间戳>.log
# 接线约定: 小板 GND -> 板 GND(4针第4针), 小板 RXD -> 板 OUT(第3针), 小板 TXD -> 板 IN(第2针), 3V3 不接
param(
    [string]$Port = 'COM9',
    [int]$Baud = 115200,
    [int]$Seconds = 120
)

$logDir = 'E:\H3C\logs'
if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Path $logDir -Force | Out-Null }
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logPath = Join-Path $logDir "uart-$stamp.log"

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.ReadTimeout = 500
$sp.DtrEnable = $false      # 不要拉 DTR/RTS, 避免误触发复位
$sp.RtsEnable = $false
$sp.Encoding = [System.Text.Encoding]::GetEncoding(28591)  # Latin1 原始字节

try {
    $sp.Open()
} catch {
    Write-Output "[ERR] 打开 $Port 失败: $($_.Exception.Message)"
    exit 1
}

$fs = [System.IO.File]::Open($logPath, 'Append', 'Write')
$deadline = (Get-Date).AddSeconds($Seconds)
$total = 0

try {
    while ((Get-Date) -lt $deadline) {
        try {
            $n = $sp.BytesToRead
            if ($n -gt 0) {
                $buf = New-Object byte[] $n
                $read = $sp.Read($buf, 0, $n)
                $fs.Write($buf, 0, $read)
                $fs.Flush()
                $total += $read
                [Console]::Out.Write([System.Text.Encoding]::ASCII.GetString($buf, 0, $read))
            } else {
                Start-Sleep -Milliseconds 30
            }
        } catch [System.TimeoutException] {
            continue
        } catch {
            Write-Output "`n[ERR] 读取异常: $($_.Exception.Message)"
            break
        }
    }
} finally {
    $fs.Close()
    if ($sp.IsOpen) { $sp.Close() }
    $sp.Dispose()
}

Write-Output "`n[OK] 共收到 $total 字节, 日志: $logPath"