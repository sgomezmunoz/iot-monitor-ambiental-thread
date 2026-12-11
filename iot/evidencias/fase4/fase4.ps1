param([int]$ObsSecs = 100, [string]$Port = "COM4")
$GAB = "fd4e:f649:6e94:4db7:b32b:ef20:79bb:cd94"
$VEN = "fd4e:f649:6e94:4db7:d6c3:2c33:fa13:62b7"
$ansi = [regex]'\x1b\[[0-9;]*[A-Za-z]'
$script:buf = ""
function Ts { (Get-Date).ToString("yyyy-MM-dd HH:mm:ss.fff") }
function Log($l) { Write-Output "[$(Ts)] $l" }
$p = New-Object System.IO.Ports.SerialPort $Port, 115200
$p.ReadTimeout = 300; $p.WriteTimeout = 2000; $p.DtrEnable = $true; $p.RtsEnable = $false
$p.Open(); $p.DtrEnable = $false
function Pump($secs) {
  $end = (Get-Date).AddSeconds($secs)
  while ((Get-Date) -lt $end) {
    try { $script:buf += $p.ReadExisting() } catch {}
    while ($script:buf.Contains("`n")) {
      $i = $script:buf.IndexOf("`n")
      $line = $script:buf.Substring(0, $i); $script:buf = $script:buf.Substring($i + 1)
      $s = $ansi.Replace($line, "").Replace("uart:~$ ", "").TrimEnd("`r")
      if ($s.Trim()) { Log "< $s" }
    }
    Start-Sleep -Milliseconds 100
  }
}
function Cmd($c, $wait = 2) { Log "> $c"; try { $p.Write("$c`r`n") } catch { Log "!! escritura: $_" }; Pump $wait }
Log "== Fase 4 envmon: coordinador C6 #1 en $Port (PC)"
Pump 1
Cmd "" 1
Cmd "ot state"; Cmd "ot channel"; Cmd "ot panid"; Cmd "ot networkname"; Cmd "ot rloc16"
Cmd "ot ipaddr mleid"; Cmd "ot leaderdata"; Cmd "ot neighbor table"; Cmd "ot parent"
Log "== Conectividad"
Cmd "ot ping $GAB" 5
Cmd "ot ping $VEN" 5
Log "== CoAP"
Cmd "ot coap start"
Log "== Observe gabinete env/air durante $ObsSecs s"
Cmd "ot coap observe $GAB env/air" $ObsSecs
Log "== Actuador ventilador"
Cmd "ot coap put $VEN act/fan con 1" 6
Cmd "ot coap put $VEN act/fan con 0" 6
Cmd "ot coap cancel" 2
Log "== Fin"
$p.Close()
