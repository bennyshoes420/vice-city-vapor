# Sends FruitBasket-Puffco-AIO.elf to the PS5's ELF loader (port 9021).
# Don't open this one: double-click "Send to PS5 - Windows.bat", which runs it. No Python needed.
$here = $PSScriptRoot
$elf = Join-Path $here 'FruitBasket-Puffco-AIO.elf'
$ipFile = Join-Path $here 'ps5-ip.txt'
$port = 9021

function Finish($code) { Write-Host ''; Read-Host 'Press Enter to close this window' | Out-Null; exit $code }

if (-not (Test-Path -LiteralPath $elf)) {
    Write-Host "Can't find FruitBasket-Puffco-AIO.elf next to this file. Unzip the whole download, then try again." -ForegroundColor Red
    Finish 1
}

$last = ''
if (Test-Path -LiteralPath $ipFile) { $last = ([string](Get-Content -LiteralPath $ipFile -Raw)).Trim() }
Write-Host 'Send FruitBasket + Puffco to your PS5'
Write-Host "(The PS5's IP is in Settings > Network > Connection Status > View Connection Status)"
Write-Host ''
$prompt = if ($last) { "PS5 IP address (press Enter for $last)" } else { 'PS5 IP address' }
$ip = ([string](Read-Host $prompt)).Trim()
if (-not $ip) { $ip = $last }
if (-not $ip) { Write-Host 'No IP address entered.' -ForegroundColor Red; Finish 1 }
if ($ip -match '^(.+):(\d+)$') { $ip = $Matches[1]; $port = [int]$Matches[2] }   # 192.168.1.50:9020 for another port

Write-Host "Sending to ${ip}:$port ..."
$bytes = [IO.File]::ReadAllBytes($elf)
$client = New-Object System.Net.Sockets.TcpClient
try {
    $wait = $client.BeginConnect($ip, $port, $null, $null)
    if (-not $wait.AsyncWaitHandle.WaitOne(5000)) { throw 'no answer' }
    $client.EndConnect($wait)
    $stream = $client.GetStream()
    $stream.Write($bytes, 0, $bytes.Length)
    $stream.Flush()
    $client.Client.Shutdown([System.Net.Sockets.SocketShutdown]::Send)   # end of file: the loader runs it
    Start-Sleep -Milliseconds 500
    $client.Close()
} catch {
    $client.Close()
    Write-Host "Couldn't reach $ip on port $port." -ForegroundColor Red
    Write-Host 'Check that the PS5 is jailbroken with its ELF loader running, that the IP is right,'
    Write-Host 'and that this PC is on the same network as the PS5.'
    Finish 1
}
try { Set-Content -LiteralPath $ipFile -Value $ip -ErrorAction SilentlyContinue } catch { }   # remembered for next time
Write-Host 'Sent. Wait for "FruitBasket is ready" on the PS5, then start GTA VI.' -ForegroundColor Green
Finish 0
