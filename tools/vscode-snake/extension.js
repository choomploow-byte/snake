"use strict";

const vscode = require("vscode");
const cp = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const selector = { language: "snake", scheme: "file" };

const namespaces = [
  "console",
  "cpu",
  "math",
  "file",
  "time",
  "system",
  "input",
  "audio",
  "render2d",
  "render3d",
  "json",
  "net",
  "task",
  "args",
  "env",
  "sqlite",
  "storage",
  "cache",
  "discord",
  "config",
  "log",
  "runtime",
  "health",
  "metrics",
  "process",
  "http_server",
  "events",
  "scheduler",
  "Key",
  "MouseButton",
  "GamepadButton"
];

const keywords = [
  "if",
  "then",
  "else",
  "while",
  "for",
  "in",
  "break",
  "continue",
  "fn",
  "const",
  "enum",
  "try",
  "catch",
  "return",
  "and",
  "or",
  "not",
  "t",
  "true",
  "false"
];

const types = ["bool", "int", "float", "str", "list", "dict", "tuple", "object", "native", "error", "void", "none"];

const functions = {
  "assert": sig("assert(condition)", "void", ["condition"], "Fails with a source diagnostic when condition is false.", "assert(${1:condition})"),
  "assert.raises": sig("assert.raises(function)", "void", ["function"], "Passes when a zero-argument Snake function raises an error.", "raises(${1:function_name})"),
  "str.len": sig("str.len(value)", "int", ["value"], "Returns the number of Unicode characters in a string.", "len(${1:value})"),
  "str.upper": sig("str.upper(value)", "str", ["value"], "Converts ASCII letters to uppercase.", "upper(${1:value})"),
  "str.lower": sig("str.lower(value)", "str", ["value"], "Converts ASCII letters to lowercase.", "lower(${1:value})"),
  "str.trim": sig("str.trim(value)", "str", ["value"], "Removes leading and trailing whitespace.", "trim(${1:value})"),
  "str.split": sig("str.split(value, delimiter)", "list", ["value", "delimiter"], "Splits a string.", "split(${1:value}, ${2:delimiter})"),
  "str.contains": sig("str.contains(value, search)", "bool", ["value", "search"], "Tests whether text occurs.", "contains(${1:value}, ${2:search})"),
  "str.replace": sig("str.replace(value, search, replacement)", "str", ["value", "search", "replacement"], "Replaces all matching text.", "replace(${1:value}, ${2:search}, ${3:replacement})"),
  "str.slice": sig("str.slice(value, start, end)", "str", ["value", "start", "end"], "Returns a Unicode code-point slice.", "slice(${1:value}, ${2:start}, ${3:end})"),
  "str.index_of": sig("str.index_of(value, search)", "int", ["value", "search"], "Returns a code-point index or -1.", "index_of(${1:value}, ${2:search})"),
  "list.append": sig("list.append(target, value)", "void", ["target", "value"], "Appends to a shared list.", "append(${1:target}, ${2:value})"),
  "list.remove": sig("list.remove(target, value)", "bool", ["target", "value"], "Removes the first equal value.", "remove(${1:target}, ${2:value})"),
  "list.insert": sig("list.insert(target, index, value)", "void", ["target", "index", "value"], "Inserts a value at an index.", "insert(${1:target}, ${2:index}, ${3:value})"),
  "list.length": sig("list.length(value)", "int", ["value"], "Returns list length.", "length(${1:value})"),
  "list.contains": sig("list.contains(value, search)", "bool", ["value", "search"], "Tests list membership.", "contains(${1:value}, ${2:search})"),
  "list.sort": sig("list.sort(target)", "void", ["target"], "Stable in-place numeric or string sort.", "sort(${1:target})"),
  "list.reverse": sig("list.reverse(target)", "void", ["target"], "Reverses a list in place.", "reverse(${1:target})"),
  "list.slice": sig("list.slice(value, start, end)", "list", ["value", "start", "end"], "Returns a copied list slice.", "slice(${1:value}, ${2:start}, ${3:end})"),
  "fail": sig("fail(message)", "void", ["message"], "Raises a catchable explicit_failure error.", "fail(${1:\"message\"})"),
  "json.parse": sig("json.parse(text)", "value", ["text"], "Parses bounded UTF-8 JSON into Snake values.", "parse(${1:text})"),
  "json.stringify": sig("json.stringify(value, pretty=false)", "str", ["value", "pretty"], "Serializes a JSON-compatible Snake value.", "stringify(${1:value})"),
  "dict.from_object": sig("dict.from_object(value)", "dict", ["value"], "Recursively converts an object to dictionaries.", "from_object(${1:value})"),
  "object.from_dict": sig("object.from_dict(value)", "object", ["value"], "Recursively converts dictionaries to objects.", "from_dict(${1:value})"),
  "net.http.request": sig("net.http.request(method, url)", "native", ["method", "url"], "Creates an HTTP request builder.", "request(${1:str(\"GET\")}, ${2:url})"),
  "net.http.get": sig("net.http.get(url, headers, timeout_ms)", "object", ["url", "headers", "timeout_ms"], "Performs a native HTTP GET.", "get(${1:url}, dict(), int(10000))"),
  "net.http.post": sig("net.http.post(url, body, headers, timeout_ms)", "object", ["url", "body", "headers", "timeout_ms"], "Performs a native HTTP POST.", "post(${1:url}, ${2:body}, dict(), int(10000))"),
  "net.http.start_get": sig("net.http.start_get(url, headers, timeout_ms)", "native", ["url", "headers", "timeout_ms"], "Starts bounded asynchronous HTTP GET work.", "start_get(${1:url}, dict(), int(10000))"),
  "net.http.start_post": sig("net.http.start_post(url, body, headers, timeout_ms)", "native", ["url", "body", "headers", "timeout_ms"], "Starts bounded asynchronous HTTP POST work.", "start_post(${1:url}, ${2:body}, dict(), int(10000))"),
  "net.http.start_put": sig("net.http.start_put(url, headers, timeout_ms)", "native", ["url", "headers", "timeout_ms"], "Starts an asynchronous PUT.", "start_put(${1:url}, dict(), int(10000))"),
  "net.http.start_patch": sig("net.http.start_patch(url, headers, timeout_ms)", "native", ["url", "headers", "timeout_ms"], "Starts an asynchronous PATCH.", "start_patch(${1:url}, dict(), int(10000))"),
  "net.http.start_delete": sig("net.http.start_delete(url, headers, timeout_ms)", "native", ["url", "headers", "timeout_ms"], "Starts an asynchronous DELETE.", "start_delete(${1:url}, dict(), int(10000))"),
  "net.http.start_get_stream": sig("net.http.start_get_stream(url, headers, timeout_ms)", "native", ["url", "headers", "timeout_ms"], "Starts a bounded SSE GET.", "start_get_stream(${1:url}, dict(), int(10000))"),
  "net.http.mock": sig("net.http.mock(pattern, response)", "void", ["pattern", "response"], "Installs a test-only HTTP double.", "mock(${1:pattern}, ${2:response})"),
  "net.url.build": sig("net.url.build(base, path_segments, query)", "str", ["base", "path_segments", "query"], "Builds a safely encoded URL.", "build(${1:base}, ${2:list()}, ${3:dict()})"),
  "net.http.is_done": sig("net.http.is_done(handle)", "bool", ["handle"], "Tests asynchronous HTTP completion.", "is_done(${1:handle})"),
  "net.http.result": sig("net.http.result(handle)", "object", ["handle"], "Consumes a completed HTTP result.", "result(${1:handle})"),
  "net.http.cancel": sig("net.http.cancel(handle)", "void", ["handle"], "Cancels delivery of an asynchronous HTTP result.", "cancel(${1:handle})"),
  "net.websocket.connect": sig("net.websocket.connect(url, timeout_ms)", "int", ["url", "timeout_ms"], "Connects a native ws/wss WebSocket.", "connect(${1:url}, int(10000))"),
  "net.websocket.start_connect": sig("net.websocket.start_connect(url, timeout_ms)", "native", ["url", "timeout_ms"], "Starts an awaitable WebSocket connection.", "start_connect(${1:url}, int(10000))"),
  "net.websocket.is_open": sig("net.websocket.is_open(handle)", "bool", ["handle"], "Tests whether a WebSocket is open.", "is_open(${1:handle})"),
  "net.websocket.send_text": sig("net.websocket.send_text(handle, text)", "void", ["handle", "text"], "Sends one UTF-8 text message.", "send_text(${1:handle}, ${2:text})"),
  "net.websocket.send_binary": sig("net.websocket.send_binary(handle, bytes)", "void", ["handle", "bytes"], "Sends integer-byte binary data.", "send_binary(${1:handle}, ${2:bytes})"),
  "net.websocket.receive": sig("net.websocket.receive(handle, payload_limit?)", "object", ["handle", "payload_limit"], "Synchronously receives one bounded WebSocket message.", "receive(${1:handle})"),
  "net.websocket.close": sig("net.websocket.close(handle)", "void", ["handle"], "Performs a graceful WebSocket close.", "close(${1:handle})"),
  "task.start": sig("task.start(function)", "int", ["function"], "Starts a cooperative zero-argument void function.", "start(${1:function_name})"),
  "task.await": sig("task.await(awaitable)", "value", ["awaitable"], "Suspends the current task while the event loop continues.", "await(${1:awaitable})"),
  "task.await_all": sig("task.await_all(awaitables)", "list", ["awaitables"], "Awaits all submitted operations in input order.", "await_all(${1:list()})"),
  "task.await_any": sig("task.await_any(awaitables)", "value", ["awaitables"], "Returns the first completed awaitable result.", "await_any(${1:list()})"),
  "task.sleep": sig("task.sleep(seconds)", "void", ["seconds"], "Sleeps the current task while sibling work advances.", "sleep(${1:float(1.0)})"),
  "task.timer": sig("task.timer(seconds, result?)", "native", ["seconds", "result"], "Creates a native timer awaitable.", "timer(${1:float(1.0)})"),
  "task.on_cancel": sig("task.on_cancel(function)", "void", ["function"], "Registers ordered task cancellation cleanup.", "on_cancel(${1:function_name})"),
  "task.supervise": sig("task.supervise(function, max_restarts, backoff_seconds)", "int", ["function", "max_restarts", "backoff_seconds"], "Restarts a failed task with exponential backoff.", "supervise(${1:function_name}, int(${2:5}), float(${3:2.0}))"),
  "task.worker_count": sig("task.worker_count()", "int", [], "Returns the shared native worker count.", "worker_count()"),
  "task.wait": sig("task.wait(seconds)", "void", ["seconds"], "Suspends the current cooperative task.", "wait(${1:float(1.0)})"),
  "task.yield": sig("task.yield()", "void", [], "Yields to the next ready cooperative task.", "yield()"),
  "task.await_http": sig("task.await_http(handle)", "void", ["handle"], "Suspends until asynchronous HTTP completes.", "await_http(${1:handle})"),
  "task.poll": sig("task.poll()", "bool", [], "Runs ready cooperative work without sleeping.", "poll()"),
  "task.run": sig("task.run()", "void", [], "Drains cooperative work.", "run()"),
  "task.cancel": sig("task.cancel(handle)", "void", ["handle"], "Cancels future execution of a task.", "cancel(${1:handle})"),
  "task.is_done": sig("task.is_done(handle)", "bool", ["handle"], "Tests task completion or cancellation.", "is_done(${1:handle})"),
  "args.get": sig("args.get(index, fallback=...)", "str/value", ["index", "fallback"], "Reads a positional script argument.", "get(${1:int(0)}, fallback=${2:str(\"\")})"),
  "args.count": sig("args.count()", "int", [], "Returns positional script argument count.", "count()"),
  "env.get": sig("env.get(name, fallback=...)", "str/value", ["name", "fallback"], "Reads an environment variable without mutation.", "get(${1:str(\"NAME\")}, fallback=${2:str(\"\")})"),
  "env.has": sig("env.has(name)", "bool", ["name"], "Tests whether an environment variable exists.", "has(${1:str(\"NAME\")})"),
  "sqlite.open": sig("sqlite.open(path)", "native", ["path"], "Opens a SQLite database or :memory: connection.", "open(${1:str(\":memory:\")})"),
  "storage.kv_open": sig("storage.kv_open(path)", "native", ["path"], "Opens an atomic JSON-compatible key/value store.", "kv_open(${1:path})"),
  "storage.json_file": sig("storage.json_file(path)", "native", ["path"], "Opens an atomic JSON state file.", "json_file(${1:path})"),
  "cache.create": sig("cache.create(max_entries, ttl_seconds)", "native", ["max_entries", "ttl_seconds"], "Creates a process-local TTL LRU cache.", "create(int(${1:500}), float(${2:60.0}))"),
  "discord.client": sig("discord.client(token)", "native", ["token"], "Creates a Discord client.", "client(${1:token})"),
  "discord.mock_client": sig("discord.mock_client()", "native", [], "Creates a deterministic test client.", "mock_client()"),
  "discord.command_router": sig("discord.command_router(prefix)", "native", ["prefix"], "Creates a message command router.", "command_router(${1:str(\"!\")})"),
  "discord.guild_config": sig("discord.guild_config(store)", "native", ["store"], "Creates per-guild configuration over SQLite, KV, JSON-file, or cache storage.", "guild_config(${1:store})"),
  "discord.webhook.send": sig("discord.webhook.send(url, payload)", "native", ["url", "payload"], "Sends a Discord webhook payload.", "send(${1:url}, ${2:payload})"),
  "discord.verify_interaction": sig("discord.verify_interaction(request, public_key)", "bool", ["request", "public_key"], "Verifies Discord Ed25519 request headers and body.", "verify_interaction(${1:request}, ${2:public_key})"),
  "config.load": sig("config.load(path, fallback=...)", "dict", ["path", "fallback"], "Loads TOML or JSON configuration.", "load(${1:path}, fallback=${2:dict()})"),
  "log.set_level": sig("log.set_level(level)", "void", ["level"], "Sets the minimum structured log level.", "set_level(${1:str(\"info\")})"),
  "log.set_format": sig("log.set_format(format)", "void", ["format"], "Chooses plain or json log output.", "set_format(${1:str(\"plain\")})"),
  "log.debug": sig("log.debug(message, fields?)", "void", ["message", "fields"], "Writes a debug event.", "debug(${1:message}, ${2:dict()})"),
  "log.info": sig("log.info(message, fields?)", "void", ["message", "fields"], "Writes an info event.", "info(${1:message}, ${2:dict()})"),
  "log.warn": sig("log.warn(message, fields?)", "void", ["message", "fields"], "Writes a warning event.", "warn(${1:message}, ${2:dict()})"),
  "log.error": sig("log.error(message, fields?)", "void", ["message", "fields"], "Writes an error event.", "error(${1:message}, ${2:dict()})"),
  "runtime.on_shutdown": sig("runtime.on_shutdown(function)", "void", ["function"], "Registers ordered graceful cleanup.", "on_shutdown(${1:function_name})"),
  "runtime.shutdown": sig("runtime.shutdown()", "void", [], "Requests graceful shutdown.", "shutdown()"),
  "health.set_check": sig("health.set_check(name, function)", "void", ["name", "function"], "Registers a named health check.", "set_check(${1:name}, ${2:function_name})"),
  "health.status": sig("health.status()", "dict", [], "Runs and returns health checks.", "status()"),
  "metrics.increment": sig("metrics.increment(name, amount?)", "void", ["name", "amount"], "Increments an in-memory counter.", "increment(${1:name})"),
  "metrics.gauge": sig("metrics.gauge(name, value)", "void", ["name", "value"], "Sets an in-memory gauge.", "gauge(${1:name}, ${2:value})"),
  "metrics.snapshot": sig("metrics.snapshot()", "dict", [], "Returns all counters and gauges.", "snapshot()"),
  "process.pid": sig("process.pid()", "int", [], "Returns the process id.", "pid()"),
  "process.uptime": sig("process.uptime()", "float", [], "Returns process uptime seconds.", "uptime()"),
  "process.on_signal": sig("process.on_signal(name, function)", "void", ["name", "function"], "Registers an advanced signal callback.", "on_signal(${1:name}, ${2:function_name})"),
  "http_server.create": sig("http_server.create()", "native", [], "Creates a minimal HTTP server.", "create()"),
  "http_server.response": sig("http_server.response()", "native", [], "Creates a fluent response value.", "response()"),
  "http_server.text_response": sig("http_server.text_response(status, text)", "native", ["status", "text"], "Creates a text response.", "text_response(int(${1:200}), ${2:text})"),
  "http_server.json_response": sig("http_server.json_response(status, data)", "native", ["status", "data"], "Creates a JSON response.", "json_response(int(${1:200}), ${2:data})"),
  "http_server.stream_response": sig("http_server.stream_response(status)", "native", ["status"], "Creates an SSE response.", "stream_response(int(${1:200}))"),
  "events.on": sig("events.on(name, function)", "void", ["name", "function"], "Registers an ordered in-process event handler.", "on(${1:name}, ${2:function_name})"),
  "events.emit": sig("events.emit(name, payload)", "int", ["name", "payload"], "Emits a synchronous in-process event.", "emit(${1:name}, ${2:payload})"),
  "scheduler.every": sig("scheduler.every(seconds, function)", "int", ["seconds", "function"], "Schedules a recurring interval callback.", "every(${1:float(60.0)}, ${2:function_name})"),
  "scheduler.cron": sig("scheduler.cron(expression, function)", "int", ["expression", "function"], "Schedules a five-field cron callback.", "cron(${1:str(\"* * * * *\")}, ${2:function_name})"),
  "scheduler.cancel": sig("scheduler.cancel(handle)", "bool", ["handle"], "Cancels a scheduled job.", "cancel(${1:handle})"),
  "scheduler.clear": sig("scheduler.clear()", "void", [], "Cancels all scheduled jobs.", "clear()"),
  "console.print": sig("console.print(value)", "void", ["value"], "Prints a value followed by a newline.", "print(${1:value})"),
  "console.warn": sig("console.warn(value)", "void", ["value"], "Prints a warning to stderr.", "warn(${1:value})"),
  "console.error": sig("console.error(value)", "void", ["value"], "Prints an error value to stderr.", "error(${1:value})"),
  "console.clear": sig("console.clear()", "void", [], "Clears the console.", "clear()"),
  "console.input": sig("console.input(prompt, lf(type))", "str/int/float/bool", ["prompt", "lf(type)"], "Prompts until input matches the requested type.", "input(${1:\"Prompt\"}, lf(${2:int}))"),

  "file.exists": sig("file.exists(path)", "bool", ["path"], "Returns true when a path exists.", "exists(${1:path})"),
  "file.read": sig("file.read(path)", "str", ["path"], "Reads a text file.", "read(${1:path})"),
  "file.write": sig("file.write(path, content)", "bool", ["path", "content"], "Writes content, replacing the file.", "write(${1:path}, ${2:content})"),
  "file.append": sig("file.append(path, content)", "bool", ["path", "content"], "Appends content to a file.", "append(${1:path}, ${2:content})"),
  "file.delete": sig("file.delete(path)", "bool", ["path"], "Deletes a file.", "delete(${1:path})"),

  "math.abs": sig("math.abs(value)", "number", ["value"], "Absolute value.", "abs(${1:value})"),
  "math.min": sig("math.min(a, b)", "number", ["a", "b"], "Smaller of two numbers.", "min(${1:a}, ${2:b})"),
  "math.max": sig("math.max(a, b)", "number", ["a", "b"], "Larger of two numbers.", "max(${1:a}, ${2:b})"),
  "math.clamp": sig("math.clamp(value, minimum, maximum)", "number", ["value", "minimum", "maximum"], "Clamps a number inclusively.", "clamp(${1:value}, ${2:minimum}, ${3:maximum})"),
  "math.round": sig("math.round(value)", "int", ["value"], "Rounds a number.", "round(${1:value})"),
  "math.floor": sig("math.floor(value)", "int", ["value"], "Rounds down.", "floor(${1:value})"),
  "math.ceil": sig("math.ceil(value)", "int", ["value"], "Rounds up.", "ceil(${1:value})"),
  "math.sqrt": sig("math.sqrt(value)", "float", ["value"], "Square root.", "sqrt(${1:value})"),
  "math.power": sig("math.power(a, b)", "float", ["a", "b"], "Raises a to b.", "power(${1:a}, ${2:b})"),
  "math.pow": sig("math.pow(a, b)", "float", ["a", "b"], "Raises a to b.", "pow(${1:a}, ${2:b})"),
  "math.sin": sig("math.sin(value)", "float", ["value"], "Sine.", "sin(${1:value})"),
  "math.cos": sig("math.cos(value)", "float", ["value"], "Cosine.", "cos(${1:value})"),
  "math.tan": sig("math.tan(value)", "float", ["value"], "Tangent.", "tan(${1:value})"),

  "cpu.random.number": sig("cpu.random.number(start t end)", "int", ["start t end"], "Inclusive random integer range.", "number(${1:1} t ${2:10})"),
  "cpu.random.float": sig("cpu.random.float(start, end)", "float", ["start", "end"], "Random float in a range.", "float(${1:float(0.0)}, ${2:float(1.0)})"),
  "cpu.random.bool": sig("cpu.random.bool()", "bool", [], "Random true or false.", "bool()"),

  "time.wait": sig("time.wait(seconds)", "void", ["seconds"], "Waits for a number of seconds.", "wait(${1:float(1.0)})"),
  "time.now": sig("time.now()", "float", [], "Current wall-clock time in seconds.", "now()"),
  "time.millis": sig("time.millis()", "int", [], "Monotonic milliseconds.", "millis()"),
  "time.dt": sig("time.dt()", "float", [], "Clamped monotonic seconds for the current frame.", "dt()"),
  "time.set_max_delta": sig("time.set_max_delta(seconds)", "void", ["seconds"], "Changes the frame delta cap.", "set_max_delta(${1:float(0.1)})"),

  "system.os": sig("system.os()", "str", [], "Returns the current OS name.", "os()"),
  "audio.beep": sig("audio.beep(frequency, seconds)", "void", ["frequency", "seconds"], "Plays a native Windows beep.", "beep(${1:440}, ${2:float(0.25)})"),
  "audio.load_sound": sig("audio.load_sound(path)", "int", ["path"], "Decodes and caches a PCM WAV sound.", "load_sound(${1:\"assets/sound.wav\"})"),
  "audio.load_music": sig("audio.load_music(path)", "int", ["path"], "Opens a streamed MP3 resource.", "load_music(${1:\"assets/music.mp3\"})"),
  "audio.play": sig("audio.play(sound, loop=false)", "void", ["sound", "loop"], "Plays a decoded sound.", "play(${1:sound})"),
  "audio.play_music": sig("audio.play_music(music, loop=false)", "void", ["music", "loop"], "Plays streamed music.", "play_music(${1:music}, loop=${2:true})"),
  "audio.set_volume": sig("audio.set_volume(resource, volume)", "void", ["resource", "volume"], "Sets volume from 0.0 through 1.0.", "set_volume(${1:resource}, ${2:float(0.7)})"),
  "audio.stop": sig("audio.stop(resource)", "void", ["resource"], "Stops audio playback.", "stop(${1:resource})"),
  "audio.pause": sig("audio.pause(resource)", "void", ["resource"], "Pauses audio playback.", "pause(${1:resource})"),
  "audio.resume": sig("audio.resume(resource)", "void", ["resource"], "Resumes audio playback.", "resume(${1:resource})"),

  "input.keyDown": sig("input.keyDown(key)", "bool", ["key"], "Returns true while a key is pressed.", "keyDown(${1:\"Left\"})"),
  "input.mouseX": sig("input.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "input.mouseY": sig("input.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "input.mouseDown": sig("input.mouseDown(button)", "bool", ["button"], "Mouse button state.", "mouseDown(${1:0})"),
  "input.is_key_down": sig("input.is_key_down(key)", "bool", ["key"], "True while a key is held.", "is_key_down(Key.${1:Space})"),
  "input.was_key_pressed": sig("input.was_key_pressed(key)", "bool", ["key"], "True only on the press frame.", "was_key_pressed(Key.${1:Space})"),
  "input.was_key_released": sig("input.was_key_released(key)", "bool", ["key"], "True only on the release frame.", "was_key_released(Key.${1:Space})"),
  "input.mouse_x": sig("input.mouse_x()", "float", [], "Mouse X position in client coordinates.", "mouse_x()"),
  "input.mouse_y": sig("input.mouse_y()", "float", [], "Mouse Y position in client coordinates.", "mouse_y()"),
  "input.mouse_position": sig("input.mouse_position()", "list", [], "Returns [x, y] in client coordinates.", "mouse_position()"),
  "input.is_mouse_down": sig("input.is_mouse_down(button)", "bool", ["button"], "True while a mouse button is held.", "is_mouse_down(MouseButton.${1:Left})"),
  "input.was_mouse_pressed": sig("input.was_mouse_pressed(button)", "bool", ["button"], "True only on the mouse press frame.", "was_mouse_pressed(MouseButton.${1:Left})"),
  "input.was_mouse_released": sig("input.was_mouse_released(button)", "bool", ["button"], "True only on the mouse release frame.", "was_mouse_released(MouseButton.${1:Left})"),
  "input.mouse_wheel": sig("input.mouse_wheel()", "float", [], "Returns wheel steps for the current frame.", "mouse_wheel()"),
  "input.is_gamepad_connected": sig("input.is_gamepad_connected(index)", "bool", ["index"], "Checks an XInput controller slot.", "is_gamepad_connected(${1:int(0)})"),
  "input.is_button_down": sig("input.is_button_down(index, button)", "bool", ["index", "button"], "True while a controller button is held.", "is_button_down(${1:int(0)}, GamepadButton.${2:A})"),
  "input.was_button_pressed": sig("input.was_button_pressed(index, button)", "bool", ["index", "button"], "True only on the controller press frame.", "was_button_pressed(${1:int(0)}, GamepadButton.${2:A})"),
  "input.was_button_released": sig("input.was_button_released(index, button)", "bool", ["index", "button"], "True only on the controller release frame.", "was_button_released(${1:int(0)}, GamepadButton.${2:A})"),
  "input.left_stick": sig("input.left_stick(index)", "list", ["index"], "Returns the dead-zone-adjusted left stick.", "left_stick(${1:int(0)})"),
  "input.right_stick": sig("input.right_stick(index)", "list", ["index"], "Returns the dead-zone-adjusted right stick.", "right_stick(${1:int(0)})"),
  "input.left_trigger": sig("input.left_trigger(index)", "float", ["index"], "Returns the left trigger.", "left_trigger(${1:int(0)})"),
  "input.right_trigger": sig("input.right_trigger(index)", "float", ["index"], "Returns the right trigger.", "right_trigger(${1:int(0)})"),
  "input.set_gamepad_deadzone": sig("input.set_gamepad_deadzone(value)", "void", ["value"], "Sets the analog dead zone.", "set_gamepad_deadzone(${1:float(0.18)})"),

  "render2d.open": sig("render2d.open(width, height, title)", "bool", ["width", "height", "title"], "Opens a native 2D window.", "open(${1:800}, ${2:600}, ${3:\"Snake 2D\"})"),
  "render2d.title": sig("render2d.title(title)", "void", ["title"], "Sets the 2D window title.", "title(${1:\"Snake 2D\"})"),
  "render2d.clear": sig("render2d.clear(r, g, b)", "void", ["r", "g", "b"], "Clears the 2D back buffer.", "clear(${1:18}, ${2:22}, ${3:32})"),
  "render2d.rectangle": sig("render2d.rectangle(x, y, w, h, r, g, b)", "void", ["x", "y", "w", "h", "r", "g", "b"], "Draws a filled rectangle.", "rectangle(${1:x}, ${2:y}, ${3:float(80.0)}, ${4:float(80.0)}, ${5:60}, ${6:220}, ${7:140})"),
  "render2d.circle": sig("render2d.circle(x, y, radius, r, g, b)", "void", ["x", "y", "radius", "r", "g", "b"], "Draws a filled circle.", "circle(${1:x}, ${2:y}, ${3:float(30.0)}, ${4:240}, ${5:190}, ${6:70})"),
  "render2d.line": sig("render2d.line(x1, y1, x2, y2, r, g, b)", "void", ["x1", "y1", "x2", "y2", "r", "g", "b"], "Draws a line.", "line(${1:x1}, ${2:y1}, ${3:x2}, ${4:y2}, ${5:120}, ${6:150}, ${7:255})"),
  "render2d.triangle": sig("render2d.triangle(x1, y1, x2, y2, x3, y3, r, g, b)", "void", ["x1", "y1", "x2", "y2", "x3", "y3", "r", "g", "b"], "Draws a filled triangle.", "triangle(${1:x1}, ${2:y1}, ${3:x2}, ${4:y2}, ${5:x3}, ${6:y3}, ${7:255}, ${8:180}, ${9:80})"),
  "render2d.text": sig("render2d.text(x, y, text, r, g, b)", "void", ["x", "y", "text", "r", "g", "b"], "Draws text.", "text(${1:x}, ${2:y}, ${3:\"Text\"}, ${4:240}, ${5:240}, ${6:245})"),
  "render2d.loadImage": sig("render2d.loadImage(path)", "int", ["path"], "Loads a BMP image and returns an id.", "loadImage(${1:\"image.bmp\"})"),
  "render2d.drawImage": sig("render2d.drawImage(image, x, y)", "void", ["image", "x", "y"], "Draws a loaded image.", "drawImage(${1:image}, ${2:x}, ${3:y})"),
  "render2d.load_texture": sig("render2d.load_texture(path)", "int", ["path"], "Decodes and caches PNG/BMP pixels.", "load_texture(${1:\"assets/hero.png\"})"),
  "render2d.draw_sprite": sig("render2d.draw_sprite(texture, x, y, options?)", "void", ["texture", "x", "y", "options"], "Draws a transformed, tinted sprite.", "draw_sprite(${1:texture}, ${2:x}, ${3:y})"),
  "render2d.load_font": sig("render2d.load_font(path, pixel_size)", "int", ["path", "pixel_size"], "Loads and caches a TTF font.", "load_font(${1:\"font.ttf\"}, ${2:int(24)})"),
  "render2d.draw_text": sig("render2d.draw_text(font, text, x, y, colour)", "void", ["font", "text", "x", "y", "colour"], "Draws anti-aliased TTF text.", "draw_text(${1:font}, ${2:text}, ${3:x}, ${4:y}, ${5:\"white\"})"),
  "render2d.measure_text": sig("render2d.measure_text(font, text)", "list", ["font", "text"], "Returns [width, height].", "measure_text(${1:font}, ${2:text})"),
  "render2d.rectangles_overlap": sig("render2d.rectangles_overlap(ax, ay, aw, ah, bx, by, bw, bh)", "bool", ["ax", "ay", "aw", "ah", "bx", "by", "bw", "bh"], "Tests inclusive AABB overlap.", "rectangles_overlap(${1:ax}, ${2:ay}, ${3:aw}, ${4:ah}, ${5:bx}, ${6:by}, ${7:bw}, ${8:bh})"),
  "render2d.circle_overlap": sig("render2d.circle_overlap(ax, ay, ar, bx, by, br)", "bool", ["ax", "ay", "ar", "bx", "by", "br"], "Tests inclusive circle overlap.", "circle_overlap(${1:ax}, ${2:ay}, ${3:ar}, ${4:bx}, ${5:by}, ${6:br})"),
  "render2d.present": sig("render2d.present()", "void", [], "Presents the 2D frame.", "present()"),
  "render2d.isOpen": sig("render2d.isOpen()", "bool", [], "Returns true while the window exists.", "isOpen()"),
  "render2d.closeRequested": sig("render2d.closeRequested()", "bool", [], "Returns true after the user closes the window.", "closeRequested()"),
  "render2d.close": sig("render2d.close()", "void", [], "Closes the 2D window.", "close()"),
  "render2d.keyDown": sig("render2d.keyDown(key)", "bool", ["key"], "Reads keyboard state.", "keyDown(${1:\"Left\"})"),
  "render2d.mouseX": sig("render2d.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "render2d.mouseY": sig("render2d.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "render2d.mouseDown": sig("render2d.mouseDown(button)", "bool", ["button"], "Mouse button state.", "mouseDown(${1:0})"),
  "render2d.deltaTime": sig("render2d.deltaTime()", "float", [], "Seconds since previous present.", "deltaTime()"),

  "render3d.open": sig("render3d.open(width, height, title)", "bool", ["width", "height", "title"], "Opens a Direct3D 11 window.", "open(${1:900}, ${2:650}, ${3:\"Snake 3D\"})"),
  "render3d.createScene": sig("render3d.createScene()", "bool", [], "Creates a basic 3D scene.", "createScene()"),
  "render3d.createCamera": sig("render3d.createCamera(fov)", "int", ["fov"], "Creates a perspective camera.", "createCamera(${1:float(70.0)})"),
  "render3d.createCube": sig("render3d.createCube(size)", "int", ["size"], "Creates a cube and returns its id.", "createCube(${1:float(1.6)})"),
  "render3d.load_mesh": sig("render3d.load_mesh(path)", "int", ["path"], "Parses and caches a Wavefront OBJ mesh.", "load_mesh(${1:\"assets/ship.obj\"})"),
  "render3d.create_model": sig("render3d.create_model(mesh)", "int", ["mesh"], "Creates a renderable model from a mesh.", "create_model(${1:mesh})"),
  "render3d.setPosition": sig("render3d.setPosition(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object position.", "setPosition(${1:id}, ${2:float(0.0)}, ${3:float(0.0)}, ${4:float(0.0)})"),
  "render3d.setRotation": sig("render3d.setRotation(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object rotation.", "setRotation(${1:id}, ${2:x}, ${3:y}, ${4:z})"),
  "render3d.setScale": sig("render3d.setScale(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object scale.", "setScale(${1:id}, ${2:float(1.0)}, ${3:float(1.0)}, ${4:float(1.0)})"),
  "render3d.setMaterialColor": sig("render3d.setMaterialColor(id, r, g, b)", "void", ["id", "r", "g", "b"], "Sets cube material color.", "setMaterialColor(${1:id}, ${2:70}, ${3:210}, ${4:245})"),
  "render3d.setDirectionalLight": sig("render3d.setDirectionalLight(x, y, z)", "void", ["x", "y", "z"], "Sets directional light.", "setDirectionalLight(${1:float(-0.4)}, ${2:float(-1.0)}, ${3:float(0.6)})"),
  "render3d.render": sig("render3d.render()", "void", [], "Renders one 3D frame.", "render()"),
  "render3d.isOpen": sig("render3d.isOpen()", "bool", [], "Returns true while the 3D window exists.", "isOpen()"),
  "render3d.closeRequested": sig("render3d.closeRequested()", "bool", [], "Returns true after the user closes the 3D window.", "closeRequested()"),
  "render3d.close": sig("render3d.close()", "void", [], "Closes the 3D window.", "close()"),
  "render3d.keyDown": sig("render3d.keyDown(key)", "bool", ["key"], "Reads keyboard state.", "keyDown(${1:\"Left\"})"),
  "render3d.mouseX": sig("render3d.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "render3d.mouseY": sig("render3d.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "render3d.deltaTime": sig("render3d.deltaTime()", "float", [], "Seconds since previous render.", "deltaTime()")
};

const nativeMethodSignatures = {
  header: sig("header(name, value)", "native", ["name", "value"], "Adds a header and returns the resource.", "header(${1:name}, ${2:value})"),
  query: sig("query(key, value)", "native", ["key", "value"], "Adds a query value.", "query(${1:key}, ${2:value})"),
  json_body: sig("json_body(value)", "native", ["value"], "Sets an explicit JSON body.", "json_body(${1:value})"),
  form_body: sig("form_body(values)", "native", ["values"], "Sets an explicit form body.", "form_body(${1:values})"),
  timeout: sig("timeout(milliseconds)", "native", ["milliseconds"], "Sets the native operation timeout.", "timeout(int(${1:5000}))"),
  retry: sig("retry(count, backoff, allow_unsafe=false)", "native", ["count", "backoff", "allow_unsafe"], "Configures exponential retries.", "retry(int(${1:3}), float(${2:0.5}))"),
  basic_auth: sig("basic_auth(user, password)", "native", ["user", "password"], "Adds HTTP Basic authorization.", "basic_auth(${1:user}, ${2:password})"),
  bearer_auth: sig("bearer_auth(token)", "native", ["token"], "Adds Bearer authorization.", "bearer_auth(${1:token})"),
  send: sig("send()", "native", [], "Sends or queues the native operation.", "send()"),
  ok: sig("ok()", "bool", [], "Returns true for a 2xx response.", "ok()"),
  json: sig("json()", "value", [], "Decodes bounded JSON.", "json()"),
  events: sig("events()", "list", [], "Parses buffered server-sent events.", "events()"),
  execute: sig("execute(sql, parameters)", "int", ["sql", "parameters"], "Executes parameterized SQL.", "execute(${1:sql}, ${2:list()})"),
  start_execute: sig("start_execute(sql, parameters)", "native", ["sql", "parameters"], "Starts parameterized SQL execution.", "start_execute(${1:sql}, ${2:list()})"),
  start_query: sig("start_query(sql, parameters)", "native", ["sql", "parameters"], "Starts a parameterized query.", "start_query(${1:sql}, ${2:list()})"),
  close: sig("close()", "void", [], "Closes the native resource.", "close()"),
  is_open: sig("is_open()", "bool", [], "Returns whether the resource is open.", "is_open()"),
  set: sig("set(key, value)", "native", ["key", "value"], "Stores a value.", "set(${1:key}, ${2:value})"),
  get: sig("get(key, fallback=...)", "value", ["key", "fallback"], "Gets a value with optional fallback.", "get(${1:key}, fallback=${2:none})"),
  remove: sig("remove(key)", "bool", ["key"], "Removes a value.", "remove(${1:key})"),
  load: sig("load(fallback=...)", "value", ["fallback"], "Loads persisted state.", "load(fallback=${1:dict()})"),
  save: sig("save(value)", "void", ["value"], "Atomically saves state.", "save(${1:value})"),
  clear: sig("clear()", "void", [], "Clears recorded or cached values.", "clear()"),
  on_message: sig("on_message(function)", "native", ["function"], "Registers a message callback.", "on_message(${1:function_name})"),
  on_close: sig("on_close(function)", "native", ["function"], "Registers a close callback.", "on_close(${1:function_name})"),
  on_pong: sig("on_pong(function)", "native", ["function"], "Registers a pong callback when supported.", "on_pong(${1:function_name})"),
  set_heartbeat: sig("set_heartbeat(seconds)", "native", ["seconds"], "Sets the liveness interval.", "set_heartbeat(float(${1:30.0}))"),
  set_max_payload: sig("set_max_payload(bytes)", "native", ["bytes"], "Sets the incoming payload cap.", "set_max_payload(int(${1:1048576}))"),
  send_text: sig("send_text(text)", "void", ["text"], "Sends a text message.", "send_text(${1:text})"),
  send_binary: sig("send_binary(bytes)", "void", ["bytes"], "Sends integer-byte binary data.", "send_binary(${1:bytes})"),
  start_receive: sig("start_receive()", "native", [], "Starts an awaitable receive.", "start_receive()"),
  route: sig("route(method, path, function)", "native", ["method", "path", "function"], "Registers an HTTP route.", "route(${1:str(\"GET\")}, ${2:path}, ${3:function_name})"),
  group: sig("group(prefix)", "native", ["prefix"], "Creates a prefixed route group.", "group(${1:prefix})"),
  listen: sig("listen(port, host?)", "void", ["port", "host"], "Starts the HTTP listener.", "listen(int(${1:8080}))"),
  stop: sig("stop()", "void", [], "Stops the resource.", "stop()"),
  is_listening: sig("is_listening()", "bool", [], "Returns listener state.", "is_listening()"),
  param: sig("param(name)", "str", ["name"], "Gets a route path parameter.", "param(${1:name})"),
  start_stream: sig("start_stream(status)", "native", ["status"], "Starts an SSE response.", "start_stream(int(${1:200}))"),
  write_event: sig("write_event(name, data)", "native", ["name", "data"], "Writes a server-sent event.", "write_event(${1:name}, ${2:data})"),
  add: sig("add(name, function)", "native", ["name", "function"], "Adds a command handler.", "add(${1:name}, ${2:function_name})"),
  dispatch: sig("dispatch(message)", "bool", ["message"], "Dispatches a command message.", "dispatch(${1:message})"),
  reply: sig("reply(message, payload)", "native", ["message", "payload"], "Replies with text or a rich Discord payload.", "reply(${1:message}, ${2:payload})"),
  respond: sig("respond(interaction, payload)", "native", ["interaction", "payload"], "Responds with text, embeds, or components.", "respond(${1:interaction}, ${2:payload})"),
  update: sig("update(interaction, payload)", "native", ["interaction", "payload"], "Updates the source message of a component interaction.", "update(${1:interaction}, ${2:payload})"),
  defer: sig("defer(interaction, ephemeral?)", "native", ["interaction", "ephemeral"], "Defers an interaction response, optionally ephemerally.", "defer(${1:interaction}, bool(${2:false}))"),
  followup: sig("followup(interaction, payload)", "native", ["interaction", "payload"], "Sends an interaction follow-up message.", "followup(${1:interaction}, ${2:payload})"),
  register_slash_command: sig("register_slash_command(name, description, options, guild_id?)", "void", ["name", "description", "options", "guild_id"], "Queues a slash command descriptor.", "register_slash_command(${1:name}, ${2:description}, ${3:list()})"),
  gateway_intents: sig("gateway_intents()", "int", [], "Returns the Discord intent bitfield inferred from registered callbacks.", "gateway_intents()"),
  start: sig("start()", "void", [], "Starts native background work.", "start()"),
  run: sig("run()", "void", [], "Starts and runs the shared event loop.", "run()"),
  is_done: sig("is_done()", "bool", [], "Returns awaitable completion state.", "is_done()"),
  cancel: sig("cancel()", "void", [], "Cancels the awaitable.", "cancel()"),
  result: sig("result()", "value", [], "Waits for and returns the result.", "result()")
};

const nativeFactoryMembers = [
  ["net.http.request", ["header", "query", "json_body", "form_body", "timeout", "retry", "basic_auth", "bearer_auth", "send"]],
  ["request.send", ["ok", "json", "events"]],
  ["net.http.start_", ["is_done", "cancel", "result"]],
  ["net.websocket.start_connect", ["on_message", "on_close", "on_pong", "set_heartbeat", "set_max_payload", "send_text", "send_binary", "start_receive", "is_open", "close"]],
  ["sqlite.open", ["execute", "query", "start_execute", "start_query", "is_open", "close"]],
  ["storage.kv_open", ["set", "get", "remove", "close"]],
  ["storage.json_file", ["load", "save", "close"]],
  ["cache.create", ["set", "get", "remove", "clear"]],
  ["discord.client", ["on_ready", "on_guild_create", "on_message_create", "on_reaction_add", "on_reaction_remove", "on_guild_member_add", "on_guild_member_remove", "on_interaction_create", "send", "reply", "respond", "update", "defer", "followup", "register_slash_command", "gateway_intents", "start", "run", "stop", "close"]],
  ["discord.mock_client", ["on_ready", "on_guild_create", "on_message_create", "on_interaction_create", "emit", "sent_messages", "registered_commands", "gateway_intents", "clear_sent", "send", "reply", "respond", "update", "defer", "followup"]],
  ["discord.command_router", ["add", "dispatch"]],
  ["discord.guild_config", ["get", "set"]],
  ["http_server.create", ["route", "group", "listen", "stop", "is_listening", "close"]],
  ["server.group", ["route"]],
  ["http_server.response", ["start_stream", "write_event", "header"]],
  ["http_server.stream_response", ["write_event", "header"]]
];

const namespaceMembers = buildNamespaceMembers();

let output;
let diagnostics;
let checkTimers = new Map();
let extensionContext;
let lspProcess;
let lspBuffer = Buffer.alloc(0);
let lspSequence = 1;
let lspReady = false;

function activate(context) {
  extensionContext = context;
  output = vscode.window.createOutputChannel("Snake");
  diagnostics = vscode.languages.createDiagnosticCollection("snake");
  context.subscriptions.push(output, diagnostics);

  context.subscriptions.push(vscode.commands.registerCommand("snake.runFile", runCurrentFile));
  context.subscriptions.push(vscode.commands.registerCommand("snake.checkFile", () => checkCurrentFile(true)));
  context.subscriptions.push(vscode.commands.registerCommand("snake.testFile", testCurrentFile));
  context.subscriptions.push(vscode.commands.registerCommand("snake.restartDiagnostics", restartDiagnostics));
  context.subscriptions.push(vscode.commands.registerCommand("snake.debugFile", debugCurrentFile));

  context.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, completionProvider(), ".", "("));
  context.subscriptions.push(vscode.languages.registerHoverProvider(selector, hoverProvider()));
  context.subscriptions.push(vscode.languages.registerSignatureHelpProvider(selector, signatureProvider(), "(", ","));
  context.subscriptions.push(vscode.languages.registerDocumentFormattingEditProvider(selector, formatterProvider()));
  context.subscriptions.push(vscode.languages.registerDocumentSymbolProvider(selector, symbolProvider()));
  context.subscriptions.push(vscode.languages.registerDefinitionProvider(selector, definitionProvider()));
  context.subscriptions.push(vscode.languages.registerCodeLensProvider(selector, codeLensProvider()));

  context.subscriptions.push(vscode.workspace.onDidOpenTextDocument(document => {
    sendLspOpen(document);
    if (!lspReady) scheduleDiagnostics(document);
  }));
  context.subscriptions.push(vscode.workspace.onDidSaveTextDocument(document => {
    if (!lspReady) scheduleDiagnostics(document);
  }));
  context.subscriptions.push(vscode.workspace.onDidChangeTextDocument(event => {
    if (event.document.languageId !== "snake") return;
    sendLspChange(event.document);
    if (!lspReady && vscode.workspace.getConfiguration("snake").get("diagnostics.runOnChange")) {
      scheduleDiagnostics(event.document);
    }
  }));
  context.subscriptions.push(vscode.workspace.onDidCloseTextDocument(document => sendLspClose(document)));

  context.subscriptions.push(vscode.debug.registerDebugConfigurationProvider("snake", {
    resolveDebugConfiguration(folder, config) {
      const editor = vscode.window.activeTextEditor;
      if (!config.type) config.type = "snake";
      if (!config.request) config.request = "launch";
      if (!config.name) config.name = "Debug Snake Program";
      if (!config.program && editor && editor.document.languageId === "snake") config.program = editor.document.uri.fsPath;
      config.program = config.program ? config.program.replace("${file}", editor ? editor.document.uri.fsPath : "") : config.program;
      return config;
    }
  }));
  context.subscriptions.push(vscode.debug.registerDebugAdapterDescriptorFactory("snake", {
    createDebugAdapterDescriptor(session) {
      const program = session.configuration.program;
      const uri = program ? vscode.Uri.file(program) :
        (vscode.window.activeTextEditor ? vscode.window.activeTextEditor.document.uri : undefined);
      return new vscode.DebugAdapterExecutable(findSnakeExecutable(uri), ["debug-adapter"]);
    }
  }));

  startLanguageServer();

  for (const document of vscode.workspace.textDocuments) {
    if (!lspReady) scheduleDiagnostics(document);
  }
}

function deactivate() {
  stopLanguageServer();
  if (diagnostics) diagnostics.dispose();
  if (output) output.dispose();
}

function startLanguageServer() {
  stopLanguageServer();
  const uri = vscode.window.activeTextEditor ? vscode.window.activeTextEditor.document.uri : undefined;
  const exe = findSnakeExecutable(uri);
  let processHandle;
  try {
    processHandle = cp.spawn(exe, ["language-server"], { windowsHide: true, stdio: ["pipe", "pipe", "pipe"] });
    lspProcess = processHandle;
  } catch (error) {
    output.appendLine(`Snake language server could not start: ${error.message}`);
    lspProcess = undefined;
    return;
  }
  lspBuffer = Buffer.alloc(0);
  lspReady = false;
  const initializeId = lspSequence++;
  processHandle.stdout.on("data", data => {
    if (lspProcess !== processHandle) return;
    lspBuffer = Buffer.concat([lspBuffer, data]);
    consumeLspMessages(initializeId);
  });
  processHandle.stderr.on("data", data => {
    if (lspProcess === processHandle) output.append(data.toString("utf8"));
  });
  processHandle.on("error", error => {
    if (lspProcess !== processHandle) return;
    output.appendLine(`Snake language server error: ${error.message}. CLI diagnostics remain available.`);
    lspProcess = undefined;
    lspReady = false;
    for (const document of vscode.workspace.textDocuments) scheduleDiagnostics(document);
  });
  processHandle.on("exit", code => {
    if (lspProcess !== processHandle) return;
    output.appendLine(`Snake language server exited with code ${code}. CLI diagnostics remain available.`);
    lspProcess = undefined;
    lspReady = false;
    for (const document of vscode.workspace.textDocuments) scheduleDiagnostics(document);
  });
  sendLsp({ jsonrpc: "2.0", id: initializeId, method: "initialize", params: {
    processId: process.pid,
    rootUri: vscode.workspace.workspaceFolders && vscode.workspace.workspaceFolders.length
      ? vscode.workspace.workspaceFolders[0].uri.toString() : null,
    capabilities: {}
  }});
}

function stopLanguageServer() {
  if (!lspProcess) return;
  try {
    sendLsp({ jsonrpc: "2.0", id: lspSequence++, method: "shutdown", params: null });
    sendLsp({ jsonrpc: "2.0", method: "exit", params: null });
    lspProcess.kill();
  } catch (_) {
    // Process may already be gone.
  }
  lspProcess = undefined;
  lspReady = false;
}

function sendLsp(message) {
  if (!lspProcess || !lspProcess.stdin.writable) return;
  const body = Buffer.from(JSON.stringify(message), "utf8");
  lspProcess.stdin.write(`Content-Length: ${body.length}\r\n\r\n`);
  lspProcess.stdin.write(body);
}

function consumeLspMessages(initializeId) {
  while (true) {
    const headerEnd = lspBuffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) return;
    const header = lspBuffer.subarray(0, headerEnd).toString("ascii");
    const match = header.match(/Content-Length:\s*(\d+)/i);
    if (!match) {
      lspBuffer = lspBuffer.subarray(headerEnd + 4);
      continue;
    }
    const length = Number(match[1]);
    if (lspBuffer.length < headerEnd + 4 + length) return;
    const body = lspBuffer.subarray(headerEnd + 4, headerEnd + 4 + length).toString("utf8");
    lspBuffer = lspBuffer.subarray(headerEnd + 4 + length);
    let message;
    try {
      message = JSON.parse(body);
    } catch (_) {
      continue;
    }
    if (message.id === initializeId && message.result) {
      lspReady = true;
      for (const timer of checkTimers.values()) clearTimeout(timer);
      checkTimers.clear();
      diagnostics.clear();
      sendLsp({ jsonrpc: "2.0", method: "initialized", params: {} });
      for (const document of vscode.workspace.textDocuments) sendLspOpen(document);
    } else if (message.method === "textDocument/publishDiagnostics") {
      applyLspDiagnostics(message.params);
    }
  }
}

function sendLspOpen(document) {
  if (!lspReady || !document || document.languageId !== "snake" || document.uri.scheme !== "file") return;
  sendLsp({ jsonrpc: "2.0", method: "textDocument/didOpen", params: { textDocument: {
    uri: document.uri.toString(), languageId: "snake", version: document.version, text: document.getText()
  }}});
}

function sendLspChange(document) {
  if (!lspReady || !document || document.languageId !== "snake" || document.uri.scheme !== "file") return;
  sendLsp({ jsonrpc: "2.0", method: "textDocument/didChange", params: {
    textDocument: { uri: document.uri.toString(), version: document.version },
    contentChanges: [{ text: document.getText() }]
  }});
}

function sendLspClose(document) {
  if (!lspReady || !document || document.languageId !== "snake") return;
  sendLsp({ jsonrpc: "2.0", method: "textDocument/didClose", params: {
    textDocument: { uri: document.uri.toString() }
  }});
}

function applyLspDiagnostics(params) {
  if (!params || !params.uri) return;
  const uri = vscode.Uri.parse(params.uri);
  const converted = (params.diagnostics || []).map(item => {
    const start = item.range && item.range.start ? item.range.start : { line: 0, character: 0 };
    const end = item.range && item.range.end ? item.range.end : { line: start.line, character: start.character + 1 };
    const severity = item.severity === 2 ? vscode.DiagnosticSeverity.Warning
      : item.severity === 3 ? vscode.DiagnosticSeverity.Information : vscode.DiagnosticSeverity.Error;
    const diagnostic = new vscode.Diagnostic(
      new vscode.Range(start.line, start.character, end.line, Math.max(end.character, start.character + 1)),
      item.message || "Snake diagnostic", severity);
    diagnostic.source = item.source || "Snake";
    diagnostic.code = item.code;
    return diagnostic;
  });
  diagnostics.set(uri, converted);
}

async function debugCurrentFile() {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await editor.document.save();
  await vscode.debug.startDebugging(vscode.workspace.getWorkspaceFolder(editor.document.uri), {
    type: "snake",
    request: "launch",
    name: "Debug Current Snake File",
    program: editor.document.uri.fsPath,
    stopOnEntry: true
  });
}

function sig(label, returns, params, documentation, insertText) {
  return { label, returns, params, documentation, insertText };
}

function buildNamespaceMembers() {
  const map = new Map();
  for (const ns of namespaces) map.set(ns, []);
  map.set("cpu.random", []);
  for (const fullName of Object.keys(functions)) {
    const parts = fullName.split(".");
    for (let i = 1; i < parts.length; i++) {
      const base = parts.slice(0, i).join(".");
      const member = parts[i];
      if (!map.has(base)) map.set(base, []);
      if (!map.get(base).includes(member)) map.get(base).push(member);
    }
  }
  map.set("math", [...new Set([...(map.get("math") || []), "pi", "e"])]);
  map.set("Key", ["A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "Left", "Right", "Up", "Down", "Space", "Escape", "Enter", "Shift", "Control", "Alt", "Tab", "Backspace", "Home", "End", "PageUp", "PageDown", "Insert", "Delete", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"]);
  map.set("MouseButton", ["Left", "Right", "Middle"]);
  map.set("GamepadButton", ["A", "B", "X", "Y", "Start", "Back", "LeftThumb", "RightThumb", "LeftShoulder", "RightShoulder", "DpadUp", "DpadDown", "DpadLeft", "DpadRight"]);
  return map;
}

function completionProvider() {
  return {
    provideCompletionItems(document, position) {
      const linePrefix = document.lineAt(position).text.slice(0, position.character);
      const memberMatch = linePrefix.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*)\.([A-Za-z_]*)$/);
      if (memberMatch) {
        return completionsForMember(document, memberMatch[1]);
      }

      const items = [];
      for (const keyword of keywords) items.push(item(keyword, vscode.CompletionItemKind.Keyword, "Snake keyword"));
      for (const typeName of types) {
        const completion = item(typeName, vscode.CompletionItemKind.TypeParameter, "Snake type");
        if (["bool", "int", "float", "str", "list", "dict", "tuple", "object"].includes(typeName)) {
          completion.insertText = new vscode.SnippetString(`${typeName}(\${1})`);
        }
        items.push(completion);
      }
      for (const ns of namespaces) items.push(item(ns, vscode.CompletionItemKind.Module, "Snake built-in namespace"));
      items.push(functionCompletion("combine", "combine(value)", "Convert joined values into one str.", "combine(${1:\"Hello \"} ++ ${2:name})"));
      items.push(functionCompletion("lf", "lf(type, range?, validator?, fallback=?)", "Typed input conversion and validation contract.", "lf(${1:int}, ${2:1} t ${3:10}, fallback=${4:int(0)})"));
      items.push(functionCompletion("assert", "assert(condition)", "Fails with a source diagnostic when condition is false.", "assert(${1:condition})"));
      items.push(functionCompletion("fail", "fail(message)", "Raises a catchable explicit_failure error.", "fail(${1:\"message\"})"));

      for (const variable of findVariables(document)) items.push(item(variable.name, vscode.CompletionItemKind.Variable, variable.detail));
      for (const fn of findFunctions(document)) items.push(functionCompletion(fn.name, fn.signature, "User-defined Snake function.", `${fn.name}(${fn.snippetArgs})`));
      return items;
    }
  };
}

function completionsForMember(document, base) {
  const members = [...(namespaceMembers.get(base) || [])];
  for (const member of inferredNativeMembers(document, base)) {
    if (!members.includes(member)) members.push(member);
  }
  for (const member of findEnumMembers(document, base)) {
    if (!members.includes(member)) members.push(member);
  }
  for (const property of findObjectProperties(document, base)) {
    if (!members.includes(property)) members.push(property);
  }
  if (findCatchNames(document).includes(base)) {
    for (const field of ["message", "category", "file", "line", "column"]) {
      if (!members.includes(field)) members.push(field);
    }
  }
  return members.map(memberName => {
    const full = `${base}.${memberName}`;
    if (namespaceMembers.has(full)) return item(memberName, vscode.CompletionItemKind.Module, `${full} namespace`);
    if (full === "math.pi") return item(memberName, vscode.CompletionItemKind.Constant, "math.pi: float");
    const meta = functions[full] || nativeMethodSignatures[memberName];
    if (meta) return functionCompletion(memberName, meta.label, meta.documentation, meta.insertText);
    return item(memberName, vscode.CompletionItemKind.Property, full);
  });
}

function inferredNativeMembers(document, base) {
  const escaped = base.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  const expressionPattern = new RegExp(`\\b${escaped}\\s*=\\s*([^\\r\\n]+)`, "g");
  let expression = "";
  let match;
  while ((match = expressionPattern.exec(document.getText())) !== null) expression = match[1];
  if (!expression) return [];
  for (const [factory, members] of nativeFactoryMembers) {
    if (expression.includes(factory)) return members;
  }
  if (expression.includes("task.await") && expression.includes("websocket")) {
    return nativeFactoryMembers.find(([factory]) => factory === "net.websocket.start_connect")[1];
  }
  if (expression.includes("task.await") && (expression.includes(".send()") || expression.includes("net.http"))) {
    return ["ok", "json", "events"];
  }
  return [];
}

function item(label, kind, detail) {
  const completion = new vscode.CompletionItem(label, kind);
  completion.detail = detail;
  return completion;
}

function functionCompletion(label, detail, documentation, snippet) {
  const completion = new vscode.CompletionItem(label, vscode.CompletionItemKind.Function);
  completion.detail = detail;
  completion.documentation = documentation;
  completion.insertText = new vscode.SnippetString(snippet);
  return completion;
}

function hoverProvider() {
  return {
    provideHover(document, position) {
      const range = getDottedRange(document, position);
      if (!range) return undefined;
      const word = document.getText(range);
      const full = normalizeCallable(word);
      if (functions[full]) return hoverForFunction(full, functions[full]);
      if (full === "math.pi") return new vscode.Hover(markdown("`math.pi: float`\n\nPi constant."));
      if (namespaces.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nBuilt-in Snake namespace.`));
      if (keywords.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nSnake keyword.`));
      if (types.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nSnake type.`));
      const userFn = findFunctions(document).find(fn => fn.name === full);
      if (userFn) return new vscode.Hover(markdown(`\`${userFn.signature}\`\n\nUser-defined Snake function.`));
      return undefined;
    }
  };
}

function hoverForFunction(fullName, meta) {
  return new vscode.Hover(markdown(`\`${meta.label} -> ${meta.returns}\`\n\n${meta.documentation}`));
}

function markdown(text) {
  const md = new vscode.MarkdownString(text);
  md.isTrusted = false;
  return md;
}

function signatureProvider() {
  return {
    provideSignatureHelp(document, position) {
      const call = findCallBeforePosition(document, position);
      if (!call) return undefined;
      const full = normalizeCallable(call.name);
      const meta = functions[full] || findUserFunctionMeta(document, full);
      if (!meta) return undefined;

      const help = new vscode.SignatureHelp();
      const signature = new vscode.SignatureInformation(meta.label, meta.documentation);
      signature.parameters = meta.params.map(param => new vscode.ParameterInformation(param));
      help.signatures = [signature];
      help.activeSignature = 0;
      help.activeParameter = Math.min(call.activeParameter, Math.max(0, meta.params.length - 1));
      return help;
    }
  };
}

function formatterProvider() {
  return {
    provideDocumentFormattingEdits(document) {
      const range = new vscode.Range(document.positionAt(0), document.positionAt(document.getText().length));
      const formatted = formatWithSnakeCli(document);
      if (formatted !== undefined) {
        return [vscode.TextEdit.replace(range, formatted)];
      }
      const indentUnit = " ".repeat(Number(vscode.workspace.getConfiguration("editor", document.uri).get("tabSize")) || 4);
      return [vscode.TextEdit.replace(range, formatSnake(document.getText(), indentUnit))];
    }
  };
}

function formatWithSnakeCli(document) {
  const exe = findSnakeExecutable(document.uri);
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), "snake-format-"));
  const tempFile = path.join(tempDir, path.basename(document.uri.fsPath) || "document.snk");
  try {
    fs.writeFileSync(tempFile, document.getText(), "utf8");
    cp.execFileSync(exe, ["format", tempFile], { windowsHide: true, timeout: 10000 });
    return fs.readFileSync(tempFile, "utf8");
  } catch (error) {
    output.appendLine("Snake formatter failed; using editor fallback formatter.");
    if (error && error.message) output.appendLine(error.message);
    return undefined;
  } finally {
    try {
      fs.rmSync(tempDir, { recursive: true, force: true });
    } catch (_) {
      // Best-effort cleanup.
    }
  }
}

function formatSnake(text, indentUnit) {
  const lines = text.replace(/\r\n/g, "\n").replace(/\r/g, "\n").split("\n");
  const out = [];
  for (const originalLine of lines) {
    const raw = originalLine.replace(/\t/g, indentUnit).replace(/[ \t]+$/g, "");
    const indent = Math.floor((raw.match(/^\s*/)[0].length) / indentUnit.length);
    const trimmed = raw.trim();
    if (trimmed.length === 0) {
      out.push("");
      continue;
    }

    out.push(indentUnit.repeat(indent) + normalizeInlineSpacing(trimmed));
  }

  while (out.length > 1 && out[out.length - 1] === "" && out[out.length - 2] === "") {
    out.pop();
  }
  return out.join("\n");
}

function normalizeInlineSpacing(line) {
  if (line.startsWith("~~")) return line;
  let out = "";
  let inString = false;
  let escaped = false;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (inString) {
      out += ch;
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") {
      inString = true;
      out += ch;
      continue;
    }
    out += ch;
  }
  return out
    .replace(/\s+then:/g, " then:")
    .replace(/\s+:/g, ":")
    .replace(/\s+,/g, ",")
    .replace(/,\s*/g, ", ");
}

function stripComment(line) {
  let inString = false;
  let escaped = false;
  for (let i = 0; i < line.length - 1; i++) {
    const ch = line[i];
    if (inString) {
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") inString = true;
    else if (ch === "~" && line[i + 1] === "~") return line.slice(0, i);
  }
  return line;
}

function symbolProvider() {
  return {
    provideDocumentSymbols(document) {
      const symbols = [];
      for (const fn of findFunctions(document)) {
        symbols.push(new vscode.DocumentSymbol(fn.name, fn.signature, vscode.SymbolKind.Function, fn.range, fn.selectionRange));
      }
      for (const variable of findVariables(document)) {
        symbols.push(new vscode.DocumentSymbol(variable.name, variable.detail, vscode.SymbolKind.Variable, variable.range, variable.selectionRange));
      }
      for (const enumeration of findEnums(document)) {
        symbols.push(new vscode.DocumentSymbol(enumeration.name, "Snake enum", vscode.SymbolKind.Enum,
          enumeration.range, enumeration.selectionRange));
      }
      return symbols;
    }
  };
}

function definitionProvider() {
  return {
    provideDefinition(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_][A-Za-z0-9_]*/);
      if (!range) return undefined;
      const name = document.getText(range);
      const fn = findFunctions(document).find(candidate => candidate.name === name);
      if (fn) return new vscode.Location(document.uri, fn.selectionRange);
      const variable = findVariables(document).find(candidate => candidate.name === name);
      if (variable) return new vscode.Location(document.uri, variable.selectionRange);
      return undefined;
    }
  };
}

function codeLensProvider() {
  return {
    provideCodeLenses(document) {
      if (document.languageId !== "snake" || document.lineCount === 0) return [];
      const top = new vscode.Range(0, 0, 0, 0);
      return [
        new vscode.CodeLens(top, { title: "Run Snake file", command: "snake.runFile" }),
        new vscode.CodeLens(top, { title: "Check Snake file", command: "snake.checkFile" }),
        new vscode.CodeLens(top, { title: "Test Snake file", command: "snake.testFile" })
      ];
    }
  };
}

async function runCurrentFile() {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await editor.document.save();
  const exe = findSnakeExecutable(editor.document.uri);
  const terminal = vscode.window.createTerminal("Snake");
  terminal.show();
  terminal.sendText(`${quoteForShell(exe)} run ${quoteForShell(editor.document.uri.fsPath)}`);
}

async function checkCurrentFile(showOutput) {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await runCheck(editor.document, showOutput);
}

async function testCurrentFile() {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await editor.document.save();
  const exe = findSnakeExecutable(editor.document.uri);
  const terminal = vscode.window.createTerminal("Snake Tests");
  terminal.show();
  terminal.sendText(`${quoteForShell(exe)} test ${quoteForShell(editor.document.uri.fsPath)}`);
}

function restartDiagnostics() {
  diagnostics.clear();
  startLanguageServer();
  for (const document of vscode.workspace.textDocuments) {
    if (!lspReady) scheduleDiagnostics(document);
  }
}

function scheduleDiagnostics(document) {
  if (!document || document.languageId !== "snake" || document.uri.scheme !== "file") return;
  const key = document.uri.toString();
  if (checkTimers.has(key)) clearTimeout(checkTimers.get(key));
  checkTimers.set(key, setTimeout(() => runCheck(document, false), 500));
}

async function runCheck(document, showOutput) {
  if (document.languageId !== "snake" || document.uri.scheme !== "file") return;
  const exe = findSnakeExecutable(document.uri);
  const cwd = path.dirname(document.uri.fsPath);
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), "snake-vscode-"));
  const tempFile = path.join(tempDir, path.basename(document.uri.fsPath) || "document.snk");
  fs.writeFileSync(tempFile, document.getText(), "utf8");

  return new Promise(resolve => {
    cp.execFile(exe, ["check", tempFile], { cwd, windowsHide: true, timeout: 10000 }, (error, stdout, stderr) => {
      try {
        fs.rmSync(tempDir, { recursive: true, force: true });
      } catch (_) {
        // Best-effort cleanup.
      }
      const combined = `${stdout || ""}${stderr || ""}`;
      if (showOutput) {
        output.clear();
        output.append(combined || `${path.basename(document.uri.fsPath)} is OK\n`);
        output.show(true);
      }
      if (error) {
        diagnostics.set(document.uri, parseSnakeDiagnostics(combined, document));
      } else {
        diagnostics.delete(document.uri);
      }
      resolve();
    });
  });
}

function parseSnakeDiagnostics(text, document) {
  if (!text.trim()) return [];
  const headers = [...text.matchAll(/Snake (.+?) (?:Error|Failure) in .+ at line (\d+), column (\d+)/g)];
  if (headers.length === 0) {
    return [new vscode.Diagnostic(new vscode.Range(0, 0, 0, 1), text.trim(), vscode.DiagnosticSeverity.Error)];
  }
  return headers.map((header, index) => {
    const blockStart = header.index;
    const blockEnd = index + 1 < headers.length ? headers[index + 1].index : text.length;
    const block = text.slice(blockStart, blockEnd).trim();
    const requestedLine = Math.max(0, Number(header[2]) - 1);
    const line = Math.min(requestedLine, document.lineCount - 1);
    const sourceLine = document.lineAt(line);
    const col = Math.min(Math.max(0, Number(header[3]) - 1), sourceLine.text.length);
    const underline = block.match(/^\s*(\^~*)\s*$/m);
    const length = underline ? underline[1].length : 1;
    const range = new vscode.Range(line, col, line, Math.min(sourceLine.text.length, col + length));
    const blockLines = block.split(/\r?\n/);
    const lastUnderline = blockLines.map(value => /^\s*\^~*\s*$/.test(value)).lastIndexOf(true);
    const message = (lastUnderline >= 0 ? blockLines.slice(lastUnderline + 1) : blockLines.slice(1))
      .join("\n").trim();
    const diagnostic = new vscode.Diagnostic(range, message || block, vscode.DiagnosticSeverity.Error);
    diagnostic.source = "Snake";
    return diagnostic;
  });
}

function findSnakeExecutable(uri) {
  const configured = vscode.workspace.getConfiguration("snake", uri).get("executablePath");
  if (configured && fs.existsSync(configured)) return configured;

  const folders = vscode.workspace.workspaceFolders || [];
  for (const folder of folders) {
    const candidates = [
      path.join(folder.uri.fsPath, "build", "Release", "SNK.exe"),
      path.join(folder.uri.fsPath, "build", "Debug", "SNK.exe"),
      path.join(folder.uri.fsPath, "build", "SNK.exe")
    ];
    for (const candidate of candidates) {
      if (fs.existsSync(candidate)) return candidate;
    }
  }
  return "SNK.exe";
}

function quoteForShell(value) {
  return `"${String(value).replace(/"/g, "\\\"")}"`;
}

function findVariables(document) {
  const variables = [];
  const seen = new Set();
  for (let line = 0; line < document.lineCount; line++) {
    const text = stripComment(document.lineAt(line).text);
    const match = text.match(/^\s*(?:const\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*=/);
    if (!match || seen.has(match[1])) continue;
    seen.add(match[1]);
    const start = document.lineAt(line).text.indexOf(match[1]);
    const range = new vscode.Range(line, 0, line, document.lineAt(line).text.length);
    const selectionRange = new vscode.Range(line, start, line, start + match[1].length);
    variables.push({ name: match[1], detail: "Snake variable", range, selectionRange });
  }
  return variables;
}

function findEnums(document) {
  const enums = [];
  for (let line = 0; line < document.lineCount; line++) {
    const text = stripComment(document.lineAt(line).text);
    const match = text.match(/^\s*enum\s+([A-Za-z_][A-Za-z0-9_]*)\s+then:/);
    if (!match) continue;
    const name = match[1];
    const start = document.lineAt(line).text.indexOf(name);
    const range = new vscode.Range(line, 0, line, document.lineAt(line).text.length);
    const selectionRange = new vscode.Range(line, start, line, start + name.length);
    enums.push({ name, range, selectionRange });
  }
  return enums;
}

function findCatchNames(document) {
  const names = [];
  for (let line = 0; line < document.lineCount; line++) {
    const match = stripComment(document.lineAt(line).text).match(/^\s*catch\s+([A-Za-z_][A-Za-z0-9_]*)\s+then:/);
    if (match && !names.includes(match[1])) names.push(match[1]);
  }
  return names;
}

function findEnumMembers(document, enumName) {
  const members = [];
  let inEnum = false;
  let baseIndent = 0;
  for (let line = 0; line < document.lineCount; line++) {
    const raw = document.lineAt(line).text;
    const text = stripComment(raw);
    const declaration = text.match(/^(\s*)enum\s+([A-Za-z_][A-Za-z0-9_]*)\s+then:/);
    if (declaration) {
      inEnum = declaration[2] === enumName;
      baseIndent = declaration[1].length;
      continue;
    }
    if (!inEnum || !text.trim()) continue;
    const indent = text.match(/^\s*/)[0].length;
    if (indent <= baseIndent) {
      inEnum = false;
      continue;
    }
    const member = text.trim().match(/^([A-Za-z_][A-Za-z0-9_]*)$/);
    if (member) members.push(member[1]);
  }
  return members;
}

function findObjectProperties(document, base) {
  const escaped = base.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  const expression = new RegExp(`^\\s*${escaped}\\.([A-Za-z_][A-Za-z0-9_]*)\\s*(?:=|\\+=|-=|\\*=|\/=|%=)`);
  const properties = [];
  for (let line = 0; line < document.lineCount; line++) {
    const match = stripComment(document.lineAt(line).text).match(expression);
    if (match && !properties.includes(match[1])) properties.push(match[1]);
  }
  return properties;
}

function findFunctions(document) {
  const functionsFound = [];
  for (let line = 0; line < document.lineCount; line++) {
    const text = stripComment(document.lineAt(line).text);
    const match = text.match(/^\s*fn\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*->\s*([A-Za-z_][A-Za-z0-9_]*)\s+then:/);
    if (!match) continue;
    const name = match[1];
    const params = match[2].split(",").map(part => part.trim()).filter(Boolean);
    const argNames = params.map(part => part.split(":")[0].trim()).filter(Boolean);
    const snippetArgs = argNames.map((arg, index) => `\${${index + 1}:${arg}}`).join(", ");
    const signature = `fn ${name}(${match[2].trim()}) -> ${match[3]}`;
    const start = document.lineAt(line).text.indexOf(name);
    const range = new vscode.Range(line, 0, line, document.lineAt(line).text.length);
    const selectionRange = new vscode.Range(line, start, line, start + name.length);
    functionsFound.push({ name, signature, params: argNames, returnType: match[3], snippetArgs, range, selectionRange });
  }
  return functionsFound;
}

function findUserFunctionMeta(document, name) {
  const fn = findFunctions(document).find(candidate => candidate.name === name);
  if (!fn) return undefined;
  return {
    label: `${fn.name}(${fn.params.join(", ")})`,
    params: fn.params,
    returns: fn.returnType,
    documentation: "User-defined Snake function."
  };
}

function getDottedRange(document, position) {
  return document.getWordRangeAtPosition(position, /[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*/);
}

function normalizeCallable(word) {
  return word.replace(/\.$/, "");
}

function findCallBeforePosition(document, position) {
  const text = document.lineAt(position.line).text.slice(0, position.character);
  let depth = 0;
  for (let i = text.length - 1; i >= 0; i--) {
    const ch = text[i];
    if (ch === ")") depth++;
    if (ch === "(") {
      if (depth === 0) {
        const before = text.slice(0, i).trimEnd();
        const nameMatch = before.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*)$/);
        if (!nameMatch) return undefined;
        const argsText = text.slice(i + 1);
        return { name: nameMatch[1], activeParameter: countTopLevelCommas(argsText) };
      }
      depth--;
    }
  }
  return undefined;
}

function countTopLevelCommas(text) {
  let count = 0;
  let depth = 0;
  let inString = false;
  let escaped = false;
  for (const ch of text) {
    if (inString) {
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") inString = true;
    else if (ch === "(" || ch === "[" || ch === "{") depth++;
    else if (ch === ")" || ch === "]" || ch === "}") depth = Math.max(0, depth - 1);
    else if (ch === "," && depth === 0) count++;
  }
  return count;
}

module.exports = { activate, deactivate };
