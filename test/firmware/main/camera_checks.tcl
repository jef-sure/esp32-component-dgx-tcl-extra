# The camera of the Seeed XIAO ESP32S3 Sense; on the computer the same pins give color bars.
set data {15 17 18 16 14 12 11 48}
set pins [list -data $data -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10]
proc expect {name status options} {
    if {$status != 1 || [lindex [dict get $options -errorcode] 1] ne $name} {error "expected $name, got $status $options"}
}
# the width and the height in the header of a JPEG picture
proc picture_size {picture} {
    set end [string length $picture]
    if {[string range $picture 0 1] ne "\xff\xd8" || [string range $picture end-1 end] ne "\xff\xd9"} {error "not a whole picture of $end bytes"}
    set at 2
    while {$at < $end} {
        binary scan [string range $picture $at [expr {$at + 8}]] cucuSucuSuSu mark kind length bits height width
        if {$mark != 255} break
        if {$kind == 0xc0} {return [list $width $height]}
        incr at [expr {$length + 2}]
    }
    error "no size in the picture"
}
foreach wrong {
    {-data {15 17 18}} {-data {15 17 18 16 14 12 11 11}} {-vsync 15} {-pclk -1} {-sda 200} {-frequency 0}
    {-quality 64} {-quality 0} {-frames 0} {-frames 5}
} {
    expect ESP_ERR_INVALID_ARG [catch {camera create other {*}[dict merge $pins $wrong]} message options] $options
}
foreach {size frames} {640x480 2 320x240 1 1280x720 2 1600x1200 2} {
    camera create eye -data $data -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10 -size $size -frames $frames
    if {[join [eye size] x] ne $size} {error "the size [eye size]"}
    expect ESP_ERR_INVALID_STATE [catch {camera create other {*}$pins} message options] $options
    eye capture
    set start [uptime us]
    for {set i 0} {$i < 20} {incr i} {
        set picture [eye capture]
        if {[join [picture_size $picture] x] ne $size} {error "a picture of [picture_size $picture]"}
    }
    puts "$size from [eye sensor]: [string length $picture] bytes, [expr {([uptime us] - $start) / 20000}] ms a picture"
    eye destroy
}
camera create eye -data $data -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10 -mirror -flip
expect ESP_ERR_INVALID_ARG [catch {eye capture -timeout -2} message options] $options
expect ESP_ERR_TIMEOUT [catch {eye capture -timeout 0} message options] $options
foreach what {brightness contrast saturation exposure} {
    eye adjust $what 2
    eye adjust $what -2
    eye adjust $what 0
}
expect ESP_ERR_INVALID_ARG [catch {eye adjust contrast 3} message options] $options
expect ESP_ERR_INVALID_ARG [catch {eye quality 64} message options] $options
foreach value {10 40} {
    eye quality $value
    after 500
    puts "quality $value: [string length [eye capture]] bytes"
}
# a second capture of the same camera is refused, and a camera destroyed ends the one that waits
set ended {}
after 0 {
    catch {while 1 {eye capture -timeout -1}} message options
    set ended [lindex [dict get $options -errorcode] 1]
}
after 5
expect ESP_ERR_INVALID_STATE [catch {eye capture} message options] $options
eye destroy
after 50
if {$ended ne "ESP_ERR_INVALID_STATE"} {error "the capture of a destroyed camera: $ended"}
# a camera gives all its memory back
set before [dict get [esp info] heap_internal_free]
foreach round {0 1 2 3 4 5} {
    camera create eye -data $data -vsync 38 -href 47 -pclk 13 -sda 40 -scl 39 -xclk 10 -size 320x240
    eye capture
    if {$round == 0} {puts "a camera takes [expr {$before - [dict get [esp info] heap_internal_free]}] bytes of internal RAM"}
    eye destroy
    after 20
    if {$round == 0} {set first [dict get [esp info] heap_internal_free]}
}
set last [dict get [esp info] heap_internal_free]
puts "internal heap after the first camera $first, after the last one $last"
if {$first - $last > 1024} {error "a camera keeps memory"}
puts "Camera checks passed"
