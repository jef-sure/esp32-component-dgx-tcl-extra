# The Wi-Fi driver serves a station and ESP-NOW, whichever of them ends first.
wifi_station create shared_station
esp_now create air
shared_station destroy
if {![air send ff:ff:ff:ff:ff:ff everybody]} {error "ESP-NOW without the station"}
air destroy
wifi_station create shared_station
esp_now create air
air destroy
if {[shared_station connected]} {error "a new station"}
shared_station destroy
puts "ESP-NOW beside a station checks passed"
