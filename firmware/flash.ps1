# Script nap firmware BeatBox Smart Light cho ESP32-C3
$ErrorActionPreference = "Stop"

Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host "  ESP32-C3 - BeatBox Smart Light Flash Tool               " -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan

# 1. Kich hoat moi truong ESP-IDF
$env:IDF_TOOLS_PATH = "D:\ESP-IDF\env\Espressif"
$IDF_ENV_SCRIPT = "C:\esp\esp-idf-v6.0.3\export.ps1"
if (Test-Path $IDF_ENV_SCRIPT) {
    Write-Host "[1/3] Kich hoat moi truong ESP-IDF v6.0.3..." -ForegroundColor Yellow
    . $IDF_ENV_SCRIPT
} else {
    Write-Host "Khong tim thay $IDF_ENV_SCRIPT!" -ForegroundColor Red
    exit 1
}

# 2. Tu dong tim cong COM cua ESP32-C3
Write-Host "[2/3] Dang tim cong COM cua ESP32-C3..." -ForegroundColor Yellow
$ports = [System.IO.Ports.SerialPort]::GetPortNames()

if ($ports.Count -eq 0) {
    $pnpPorts = Get-PnpDevice -Class Ports -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -like "*COM*" -or $_.FriendlyName -like "*Serial*" }
    if ($pnpPorts) {
        Write-Host "Cac cong COM duoc tim thay:" -ForegroundColor Yellow
        $pnpPorts | Format-Table FriendlyName, Status
    }
    Write-Host "KHONG TIM THAY BO MACH ESP32-C3 NAO DANG CAM!" -ForegroundColor Red
    Write-Host "-> Vui long cam cap USB noi ESP32-C3 voi may tinh va chay lai script nay!" -ForegroundColor Yellow
    exit 1
}

$targetPort = $ports[0]
if ($ports.Count -gt 1) {
    Write-Host "Phat hien nhieu cong COM: $($ports -join ', ')" -ForegroundColor Yellow
    Write-Host "Chon cong dau tien: $targetPort" -ForegroundColor Gray
} else {
    Write-Host "Tim thay cong COM: $targetPort" -ForegroundColor Green
}

# 3. Giai phong cong COM neu co monitor cu dang chiem giu
Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -like "*idf_monitor*" -or $_.CommandLine -like "*esp_idf_monitor*" } | ForEach-Object {
    Write-Host "Dong tien trinh monitor cu (PID: $($_.ProcessId)) de giai phong cong COM..." -ForegroundColor Yellow
    Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 600

# 4. Tien hanh nap firmware va bat Monitor
Write-Host "[3/3] Dang nap BeatBox Smart Light vao ESP32-C3 ($targetPort)..." -ForegroundColor Green
Write-Host "Nhan Ctrl+] de thoat Monitor." -ForegroundColor Gray
Write-Host "----------------------------------------------------------" -ForegroundColor Cyan

idf.py -p $targetPort flash monitor

