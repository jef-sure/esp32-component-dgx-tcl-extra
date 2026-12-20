# Configure the credentials of the network before building the example.
set network_ssid {}
set network_password {}
if {$network_ssid eq {}} {
    puts "Set network_ssid and network_password in the lesson script"
    return
}

set page {<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 RGB</title>
<style>body {font: 18px system-ui; margin: 3rem auto; max-width: 24rem; padding: 1rem}
input {width: 100%; height: 6rem; border: 0; cursor: pointer}</style>
<h1>RGB LED</h1>
<label for="color">LED color</label>
<input id="color" type="color" value="#000000">
<script>
document.getElementById('color').addEventListener('change', e => {
  fetch('/color?rgb=' + e.target.value.slice(1));
});
</script></html>}

wifi_station create wifi
wifi connect -ssid $network_ssid -password $network_password
led_strip create rgb -pin 48
http_server create web
mdns create discovery -hostname dgx-rgb
discovery add_service _http 80
puts "Open http://[wifi ip]/ or http://dgx-rgb.local/"

while {1} {
    set request [web wait]
    set id [dict get $request id]
    set path [dict get $request path]
    set status 200
    set type text/plain
    set body OK
    if {[dict get $request method] ne "GET"} {
        set status 405
        set body "Method not allowed"
    } elseif {$path eq "/"} {
        set type {text/html; charset=utf-8}
        set body $page
    } elseif {$path eq "/color"} {
        set query [dict get $request query]
        if {[string match "rgb=[string repeat {[0-9a-fA-F]} 6]" $query]} {
            set hex [string range $query 4 end]
            binary scan [binary format H* $hex] ccc r g b
            rgb fill [expr {$r & 255}] [expr {$g & 255}] [expr {$b & 255}]
            rgb show
        } else {
            set status 400
            set body "Invalid RGB color"
        }
    } else {
        set status 404
        set body "Not found"
    }
    if {[catch {web respond $id -status $status -type $type -body $body} message]} {
        puts "HTTP response: $message"
    }
}
