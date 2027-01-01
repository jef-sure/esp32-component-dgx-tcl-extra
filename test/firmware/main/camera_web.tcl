# The camera of the XIAO ESP32S3 Sense on the page of its own access point: a phone that joins is offered the page.
wifi_ap create point -ssid Camera -password look-at-me -address 4.3.2.1
captive_dns create names -address [point ip]
camera create eye -data {15 17 18 16 14 12 11 48} -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10 -size 640x480
http_server create web
set page {<!doctype html><meta name="viewport" content="width=device-width"><title>Camera</title>
<body style="margin:0;background:black">
<img src="/shot" style="width:100%" onload="setTimeout(() => this.src = '/shot?' + Date.now(), 20)">}
while 1 {
    set request [web wait]
    set id [dict get $request id]
    catch {
        if {[dict get $request path] eq "/shot"} {
            web respond $id -type image/jpeg -body [eye capture]
        } else {
            web respond $id -type text/html -body $page
        }
    }
}
