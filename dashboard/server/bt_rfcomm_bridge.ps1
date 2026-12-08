param(
    [string]$AddressHex = "04260317056E"
)
$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type -AssemblyName System.Runtime.WindowsRuntime

Add-Type -TypeDefinition @"
using System;
using System.Collections.Concurrent;
using System.IO;
using System.Threading;

public static class StdinPump {
    public static readonly ConcurrentQueue<string> Queue = new ConcurrentQueue<string>();
    public static volatile bool Eof = false;
    public static void Start() {
        var t = new Thread(() => {
            try {
                using (var sr = new StreamReader(Console.OpenStandardInput(), System.Text.Encoding.UTF8)) {
                    string line;
                    while ((line = sr.ReadLine()) != null) {
                        Queue.Enqueue(line);
                    }
                }
            } catch {
            } finally {
                Eof = true;
            }
        });
        t.IsBackground = true;
        t.Start();
    }
}
"@

$asTaskOp = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
$asTaskAct = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncAction' })[0]

function AwaitOp($op, $type, $ms) {
    $m = $asTaskOp.MakeGenericMethod($type)
    $t = $m.Invoke($null, @($op))
    if (-not $t.Wait($ms)) { return $null }
    return $t.Result
}
function AwaitAct($act, $ms) {
    $t = $asTaskAct.Invoke($null, @($act))
    if (-not $t.Wait($ms)) { return $false }
    return $true
}

[Windows.Devices.Bluetooth.BluetoothDevice, Windows.Devices.Bluetooth, ContentType = WindowsRuntime] | Out-Null
[Windows.Devices.Bluetooth.Rfcomm.RfcommDeviceServicesResult, Windows.Devices.Bluetooth, ContentType = WindowsRuntime] | Out-Null
[Windows.Networking.Sockets.StreamSocket, Windows.Networking.Sockets, ContentType = WindowsRuntime] | Out-Null
[Windows.Storage.Streams.DataReader, Windows.Storage.Streams, ContentType = WindowsRuntime] | Out-Null
[Windows.Storage.Streams.DataWriter, Windows.Storage.Streams, ContentType = WindowsRuntime] | Out-Null
[Windows.Storage.Streams.InputStreamOptions, Windows.Storage.Streams, ContentType = WindowsRuntime] | Out-Null

$inType = [Windows.Storage.Streams.IInputStream, Windows.Storage.Streams, ContentType = WindowsRuntime]
$outType = [Windows.Storage.Streams.IOutputStream, Windows.Storage.Streams, ContentType = WindowsRuntime]

$addr = [Convert]::ToUInt64($AddressHex.Replace(":", "").Replace("-", ""), 16)
$dev = AwaitOp ([Windows.Devices.Bluetooth.BluetoothDevice]::FromBluetoothAddressAsync($addr)) ([Windows.Devices.Bluetooth.BluetoothDevice]) 10000
if ($null -eq $dev) { [Console]::Error.WriteLine("BT_ERR:DEV_NULL"); exit 1 }

$res = AwaitOp ($dev.GetRfcommServicesAsync([Windows.Devices.Bluetooth.BluetoothCacheMode]::Uncached)) ([Windows.Devices.Bluetooth.Rfcomm.RfcommDeviceServicesResult]) 15000
if ($null -eq $res -or $res.Services.Count -eq 0) {
    $res = AwaitOp ($dev.GetRfcommServicesAsync([Windows.Devices.Bluetooth.BluetoothCacheMode]::Cached)) ([Windows.Devices.Bluetooth.Rfcomm.RfcommDeviceServicesResult]) 10000
}
$sp = $null
if ($null -ne $res) {
    foreach ($s in $res.Services) {
        if ($s.ServiceId.Uuid -eq [guid]"00001101-0000-1000-8000-00805f9b34fb") { $sp = $s }
    }
}
if ($null -eq $sp) { [Console]::Error.WriteLine("BT_ERR:NO_SPP"); exit 1 }

$sock = [Windows.Networking.Sockets.StreamSocket]::new()
if (-not (AwaitAct ($sock.ConnectAsync($sp.ConnectionHostName, $sp.ConnectionServiceName)) 20000)) {
    [Console]::Error.WriteLine("BT_ERR:CONNECT_TIMEOUT"); exit 1
}

$w = [Windows.Storage.Streams.DataWriter].GetConstructor(@($outType)).Invoke(@($sock.OutputStream))
$r = [Windows.Storage.Streams.DataReader].GetConstructor(@($inType)).Invoke(@($sock.InputStream))
$r.InputStreamOptions = [Windows.Storage.Streams.InputStreamOptions]::Partial

[StdinPump]::Start()
[Console]::Out.WriteLine("BT_BRIDGE_READY")
[Console]::Out.Flush()

$loadMethod = $asTaskOp.MakeGenericMethod([uint32])
$readTask = $loadMethod.Invoke($null, @($r.LoadAsync(512)))
$buf = ""

try {
    while ($true) {
        $cmdLine = $null
        while ([StdinPump]::Queue.TryDequeue([ref]$cmdLine)) {
            $trimmed = $cmdLine.Trim()
            if ($trimmed.Length -gt 0) {
                $null = $w.WriteString($trimmed + "`r`n")
                $null = AwaitOp ($w.StoreAsync()) ([uint32]) 5000
            }
        }
        if ([StdinPump]::Eof) { break }

        if ($readTask.IsCompleted) {
            if ($readTask.IsFaulted -or $readTask.IsCanceled) { break }
            $cnt = $readTask.Result
            if ($cnt -eq 0) { break }
            $chunk = $r.ReadString($cnt)
            $buf += $chunk
            while ($buf.Contains("`n")) {
                $idx = $buf.IndexOf("`n")
                $line = $buf.Substring(0, $idx).TrimEnd("`r")
                $buf = $buf.Substring($idx + 1)
                if ($line.Length -gt 0) {
                    [Console]::Out.WriteLine($line)
                }
            }
            [Console]::Out.Flush()
            $readTask = $loadMethod.Invoke($null, @($r.LoadAsync(512)))
        }
        Start-Sleep -Milliseconds 10
    }
} finally {
    try { $sock.Dispose() } catch { }
}
