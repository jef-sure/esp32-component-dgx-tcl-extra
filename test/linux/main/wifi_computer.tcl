# The network of the computer stands for Wi-Fi.
wifi_station create radio
if {![catch {radio ip}]} {error "an address before connect"}
check_invalid [catch {radio connect -ssid [string repeat s 33]} message options] $options
check_invalid [catch {radio connect -ssid home -password [string repeat p 65]} message options] $options
check_invalid [catch {radio connect -ssid home -timeout 0} message options] $options
radio connect -ssid home -password secret
if {![radio connected] || [radio reason] != 0} {error "no connection"}
if {![catch {radio connect -ssid home}]} {error "connected twice"}
# only an address of this computer can be listened on
tcp_socket create own_address
own_address listen -address [radio ip] -port 0
own_address destroy
radio disconnect
if {[radio connected] || ![catch {radio ip}]} {error "still connected"}
radio connect -ssid home
radio destroy

wifi_station create radio -attach 1
if {![radio connected]} {error "the computer is on the network"}
radio ip
if {![catch {radio disconnect}] || ![catch {radio connect -ssid home}]} {error "an attached station leaves the network to the program"}
radio destroy
puts "The network of the computer as Wi-Fi passed"
