# The Lites language

Lites is designed to be easy to read without putting a low ceiling on what programs can do. The simple syntax is the recommended way to write new programs. Older brace-and-semicolon syntax is still accepted for existing projects and libraries.

## 1. Variables

Every variable starts with var. The first value sets its type.

    var.name = "Alex"
    var.score = 100
    var.ready = true

You can optionally state a type:

    var.number.speed = 12
    var.text.title = "My game"
    var.bool.running = false

A variable keeps its type. Use =, += or -= to change its value.

## 2. Showing information

    show "Hello!"
    show var.name
    show "Score: " + var.score

Lites converts values to text when they are joined to a text value.

## 3. Getting input

    ask "What is your name?" save var.name
    show "Hello, " + var.name

ask stores the answer as text. Convert it with text.number(...) when you need a number.

## 4. Conditions

    when var.score >= 10
        show "Passed"
    else
        show "Try again"
    end

A single = inside a condition means equality. == also works. Other operators are !=, >, <, >= and <=.

You can chain conditions:

    when var.score >= 90
        show "Excellent"
    else when var.score >= 60
        show "Good"
    else
        show "Keep practicing"
    end

if condition ... else ... end is also supported.

Logical operators are and, or and not.

## 5. Loops

Repeat a fixed number of times:

    repeat 5
        show "Hello"
    end

Iterate over a numeric range (the end value is excluded):

    for var.i in range (0, 5)
        show var.i
    end

Repeat while a condition is true:

    var.count = 0
    while var.count < 5
        show var.count
        var.count += 1
    end

Use break to leave a loop or continue to move to its next turn.

For a game loop, create a game window and then use:

    game
        // update input, movement and drawing here
    end

The game loop runs while the window is open.

## 6. Functions

Define a function with fn. and close it with end:

    fn.greet
        show "Hello!"
    end

Call a function without parameters by writing its name:

    greet

Functions can receive variables and trailing parameters can have constant defaults:

    fn.add (var.a, var.b)
        return var.a + var.b
    end

    var.total = add(20, 22)
    show var.total

    fn.power (var.base, var.exponent = 2)
        return math.pow(var.base, var.exponent)
    end

    show power(5)  // uses the default exponent
    show power(5, 3)  // supplies an exponent

Parentheses are used when a function needs values. Default parameters must come last and use literal or constant expressions. Their types are inferred from the default unless explicitly declared. Parameters and local variables use the same var. rule.

Functions are defined at the top level of a file. Top-level variables are global; variables created inside a function are local unless they refer to an existing global.

## 7. Math and expressions

    var.radius = 5
    var.area = math.pi() * var.radius * var.radius
    show var.area

Operators: +, -, *, /, %, comparisons, and, or and not.

Common math functions include:

- math.sqrt, math.abs, math.floor, math.ceil, math.round
- math.sin, math.cos, math.tan, math.atan2
- math.min, math.max, math.clamp, math.sign, math.lerp
- math.random, math.seed, math.pow, math.log, math.pi

Trigonometric functions use radians.

## 8. Lists and arrays

Create a dynamic homogeneous list. Choose number, text or boolean operations to match its contents:

    var.scores = array.create()
    array.push.number(var.scores, 10)
    array.push.number(var.scores, 25)
    show array.get.number(var.scores, 0)

    var.names = list.create()
    list.push.text(var.names, "Alex")
    show list.get.text(var.names, 0)

Operations include create, length, push, insert, get, set, pop, remove, clear, reserve and capacity. Lists contain one value type per list (numbers, text or booleans). They can be searched, sorted, reversed, copied, printed and joined to text. Indexes start at 0. Use list.reserve and list.capacity to manage storage. Use list.free when a large collection is no longer needed. Invalid indexes and empty pops report runtime errors.

Functions can take a list or a map by naming the type in the parameter:

    fn.first (var.list.values)
        return list.get.number(var.values, 0)
    end

## 9. Dictionaries

Maps store values under text keys. Each map contains one value type: numbers, text or booleans:

    var.scores = map.create()
    map.set.number(var.scores, "Alex", 42)
    var.score = map.get.number(var.scores, "Alex")

    var.settings = map.create()
    map.set.text(var.settings, "theme", "dark")
    show map.get.text(var.settings, "theme")

Use map.has, map.length, map.remove, map.clear, map.keys and map.values.number/text/bool. Maps also support boolean values. Keys and snapshots of values are returned in sorted key order. Use map.free to release a map when finished. Reading a missing key or using the wrong value type reports a runtime error. Map keys are text and values are homogeneous.

## 10. Enums

Enums give readable names to numeric constants:

    enum Direction
        North
        East
        South = 5
        West
    end

    var.heading = Direction.East

The first value is zero by default. Values increase by one unless an explicit whole-number value is supplied. Enum members are compile-time constants.

## 11. Bitwise operations

    var.flags = bit.or(1, 4)
    var.enabled = bit.test(var.flags, 4)
    var.shifted = bit.shift_left(3, 2)

Available operations are bit.and, bit.or, bit.xor, bit.not, bit.shift_left, bit.shift_right and bit.test. They accept exact whole numbers in the safe integer range of the number representation.

## 12. Match statements

Use match/case/default for a readable selection between values:

    match var.command
        case "start"
            show "Starting"
        case "stop"
            show "Stopping"
        default
            show "Unknown command"
    end

Each case compares the match value with ==. Only the first matching case runs; default runs when no case matches.

## 13. Text, time, files and system access

Text: text.length, text.number, text.upper, text.lower, text.trim, text.contains, text.replace, text.slice, text.at, text.index, text.repeat, text.split, text.join, text.from and text.bool.

Time: time.now, time.millis and time.sleep.

Files: file.read, file.write, file.append, file.exists, file.delete, file.size, file.copy, file.move and folder. Folder helpers: folder.create, folder.exists and folder.remove (empty folders only).

System: system.env.

Most library functions use parentheses because they can take one or more values.

## 14. Images and pixels

    var.picture = image.load("picture.png")
    var.width = image.width(var.picture)
    var.height = image.height(var.picture)

    var.pixel = image.pixel.get(var.picture, 10, 10)
    image.pixel.set(var.picture, 10, 10, color.green)

Available operations include image creation, copy, free, save, pixel and channel access, crop, resize, rotate, flip, grayscale, invert, sepia, blur, edge and brightness filters, image comparison and difference images.

Pixel operations currently run on the CPU. GPU processing and parallel image loops are not implemented yet.

## 15. Basic 2D drawing and input

The current runtime includes basic window and canvas operations:

- game.create, game.quit, game.delta
- window.create, window.update, window.fullscreen
- canvas.create, canvas.clear, canvas.present
- draw.rect, draw.round_rect, draw.circle, draw.line, draw.image, draw.text
- input.update, input.key, input.pressed
- input.mouse.x, input.mouse.y, input.mouse.down, input.mouse.clicked

This is a basic 2D foundation, not a complete game engine. Physics, a full scene system, 3D rendering, GPU rendering and advanced audio are future work.

## 16. Modules and libraries

Import a local file:

    use "player.li"

Import an installed library:

    use mathlib

The simple syntax does not require a semicolon. Existing use name; statements still work.

Libraries normally contain lib.li and lites.pkg. Use lites install, lites list, lites freeze and lites uninstall to manage them. See docs/LIBRARIES.md.

## 17. Native C++ plugins

Advanced users can extend Lites with native shared libraries (DLL on Windows or SO on Linux). Plugin declarations keep their explicit block syntax:

    plugin "mathx.dll" {
        fn.number mathx.add(var.number.a, var.number.b) = "my_add";
    }

Native plugins run with the permissions of the program. Install or load only code you trust.

## 18. Comments and compatibility

Use // for a comment:

    // This is a comment
    var.level = 1

New programs can omit semicolons and braces. when, else, repeat, while, fn. and end are translated by the surface-syntax normalizer into the compiler's existing core grammar. Existing .li programs using braces and semicolons remain supported.

## 19. Current limits

Lites has two execution paths. `lites run` executes portable bytecode in the built-in interpreter; `lites build` generates a standalone x86-64 native application. Both paths use the same parser, type checker, built-in function table and runtime functions. Programs are single-threaded; recursion is limited to 5000 calls. Images must be freed when no longer needed. There is no 3D renderer, video editor, GPU compute, parallel loop system, network stack, advanced UI toolkit, debugger or profiler in this release. The compiler performs constant folding for supported literal arithmetic, comparisons and text operations, resolves built-ins through indexed lookup tables, and interns repeated string literals so they share compiled constant data. These changes reduce compiler lookup work and duplicate program data; they have not yet been benchmarked as a runtime speedup. The interpreter is not a separate reduced language: programs are checked once and lowered from the same checked syntax tree. The compiler and interpreter are tested against the same regression programs.
