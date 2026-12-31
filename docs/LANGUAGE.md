# The Lites language (0.1)

## Basics
```li
// comment
var.name = "Alex";              // type is fixed by the first value
var.number.score = 100;         // optional type: number, text, bool
var.score += 1;                 // +=  -=
show.txt ("Score " + var.score);
```
Operators: `+ - * / %`, `== != > < >= <=`, `and or not`.

## Conditions and loops
```li
{when var.score >= 10 do
    show.txt ("Passed");
else when var.score > 5 do
    show.txt ("Close");
else do
    show.txt ("Failed");
}
if (var.score > 1) { } else { }
loop.times = 10 { }
loop.each (var.i in range (0, 10)) { }     // 0..9
loop.while (var.score < 200) { var.score += 1; }
loop.game { }                              // until the window closes or game.quit()
```
`break;` and `continue;` work in loops.

## Functions
```li
fn.add (var.a, var.b) { return var.a + var.b; }
fn.greet (var.text.who) { show.txt ("Hi " + var.who); }
show.txt (fn.add (1, 2));
fn.greet ("Bo");
```
Parameters are numbers unless typed. Define functions at the top level.
Variables created at the top level are global; a function that assigns to one
changes it. Other variables inside a function are local.

## Modules / libraries
Import another `.li` file (like a library/module):

```li
use "player.li";      // path relative to the current file
use mathlib;          // library name (resolved from the Lites/libs folder)
use my.tools;         // resolves to my/tools.li inside Lites/libs
```

Libraries live in `C:\Users\...\Documents\Lites\libs` (next to `lites.exe`).
For name imports, Lites looks there for `.dll` (native library) and also `.li`
module files. This lets you share libraries across projects without changing
the Lites core.

## Library
| Area | Calls |
|---|---|
| Output, input | `show.txt(x)`, `input.read(prompt)` |
| Math | `math.sqrt abs floor ceil round sin cos tan atan2 log pow` (radians), `math.min max clamp sign lerp`, `math.random(lo, hi)` whole numbers, `math.seed(n)`, `math.pi()` |
| Text | `text.length(s)`, `text.number(s)`, `text.slice(s,start,count)`, `text.at(s,index)`, `text.index(s,needle)`, `text.upper/lower/trim(s)`, `text.contains/starts/ends(s,part)`, `text.replace(s,from,to)`, `text.repeat(s,count)`, `text.from(number)`, `text.bool(bool)` |
| Time | `time.now()` (seconds since epoch), `time.millis()` (monotonic ms), `time.sleep(seconds)` |
| Files | `folder(path)`, `file.read(path)`, `file.write(path, text)`, `file.append(path, text)`, `file.exists(path)`, `file.delete(path)`, `file.size(path)` |
| System | `system.env(name)` (empty text if missing) |
| Colors | `color.black white red green blue yellow gray transparent`, `color.rgb(r,g,b)`, `color.rgba(r,g,b,a)`; fields `.red .green .blue .alpha` |
| Images | `image.load(path)`, `image.save(img, path)` (.png .bmp .jpg), `image.create(w,h)`, `image.copy free width height` |
| Pixels | `image.pixel.get(img,x,y)`, `image.pixel.set(img,x,y,color)`, `image.channel.get(img,x,y,"red")`, `image.channel.set(img,x,y,"red",v)` |
| Transforms | `image.crop(img,x,y,w,h)`, `image.resize(img,w,h)`, `image.rotate(img,90)`, `image.flip(img,"horizontal")` |
| Filters | `image.filter.grayscale invert sepia edge(img)`, `image.filter.blur(img,radius)`, `image.filter.brightness(img,amount)` return a new image; `image.filter.apply(img,"grayscale")` changes it in place |
| Analysis | `image.compare(a,b)` = number of differing pixels, `image.difference(a,b)` = image |
| Drawing | `canvas.create(w,h)`, `canvas.clear(c,color)`, `draw.rect(c,x,y,w,h,color)`, `draw.circle(c,x,y,r,color)`, `draw.line(c,x1,y1,x2,y2,color)`, `draw.image(c,img,x,y)`, `draw.text(c,text,x,y[,color])`, `canvas.present(c)` |
| Game, window | `game.create(title)`, `game.quit()`, `game.delta()`, `window.create(title,w,h)`, `window.update()` (60 fps) |
| Keys, mouse | `input.update()`, `input.key("left" "right" "up" "down" "space" "enter" "escape" "a".."z" "0".."9")`, `input.mouse.x() y() down()` |
| Sound (Windows only) | `sound.tone(hz, seconds)`, `sound.play("file.wav")` (8/16-bit PCM WAV) |
| Smooth UI | `draw.round_rect(c,x,y,w,h,radius,color)`, `draw.text(c,text,x,y,color,size)` (size = height, each letter is size/2 wide), `draw.circle` is anti-aliased |
| Clicks, typing | `input.mouse.clicked()`, `input.pressed("5" "+" "enter" "backspace" ...)`, true for one frame |
| More | `window.fullscreen()` (Windows) |
| Tests | `test.expect(condition, message)` |

## Native C++ plugins (optional, for new built-in-style functions)
For performance or OS access, you can also bind C++ functions (no Lites core
rebuild needed). A plugin is a normal shared library (DLL on Windows, .so on Linux)
that exports functions with this signature:

```cpp
#include <cstdint>
#include <cstring>
extern "C" uint64_t my_add(const uint64_t* args) {
    double a, b; std::memcpy(&a, &args[0], 8); std::memcpy(&b, &args[1], 8);
    double r = a + b; uint64_t out; std::memcpy(&out, &r, 8); return out;
}
```

Value format (all args/results are 8-byte `uint64_t`):
- `number` / `bool`: IEEE-754 double bits (`bool` is 1.0 or 0.0)
- `text`: pointer to a C++ `std::string` object (read-only)
- `color`: packed RGBA (`r | g<<8 | b<<16 | a<<24`)
- `image`: image handle id

Declare the plugin in Lites (at top level), then call it like a normal library call:

```li
plugin "mathx.dll" {
    fn.number mathx.add(var.number.a, var.number.b) = "my_add";
}

show.txt(mathx.add(2, 3));
```

Notes:
- Put the DLL/.so next to the built program (or use an absolute path).
- Exported symbol names must match the quoted C symbol exactly.
- You can ship your own libraries to others; they just keep the DLL and the `.li` file.
- This is the extension point: add new features as plugins instead of rebuilding Lites.


## Memory and safety
- Images stay in memory until `image.free(img)`. Filters and transforms create new
  images, so free them inside loops. Using a freed image is an error.
- Equal texts are stored once and kept until the program ends. A program that
  creates endless different texts will slowly grow.
- Pixel access outside an image is an error. Drawing calls clip at the edges.
- Programs are single-threaded. Recursion stops at 5000 levels.
