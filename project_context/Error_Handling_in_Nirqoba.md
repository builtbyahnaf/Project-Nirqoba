# Nirqoba Language Semantics: Error Handling & Nullability

Nirqoba uses a value-based error handling model built around Algebraic Data Types (`Result` and `Option`). To ensure complete compatibility with the Compiler Directed Memory Management (CDMM) architecture, Nirqoba completely rejects `try/catch/throw` exception engines and stack unwinding.

Errors are deterministic data values. This preserves strict linear control flow, preventing uninitialized memory states and ensuring CDMM drop-walks execute predictably.

Author: Muhammad Tahmid Ahnaf

---

## 1. The `attempt` and `fetch_error` Engine

When an operation can fail, it returns a `Result<T, E>`. To explicitly unwrap the success value or handle the error gracefully inline, Nirqoba uses the `attempt` expression paired with a `fetch_error` block. Note that `fallback` is a nirqoba based keyword that needs implementing.

This guarantees that the target variable is always fully initialized before the program proceeds to the next line.

```nirqoba
let Config file_res = attempt file.read("config.json") fetch_error {
    
    error_type FileDoesNotExist:
        fallback Config.default();               // Recover: Provide a fallback value
        
    error_type AccessDenied OR SecurityRejected { 
        UserHandlerAPI.requestPermission(); 
        return Err(error);                       // Propagate using the implicit 'error' keyword
    }
    
    error_type CannotOpenFile OR FileCorrupted:
        return Err(error);                       // Propagate to the caller
        
    error_type default {
        print("Unexpected error: " + error.message());
        panic("System halted due to unknown config failure."); // Crash safely
    }
}; //This should guarantee the assignment is complete

// Execution only reaches here if file_res is mathematically guaranteed to be a valid Config.
server.start(file_res);

```

### Semantic Rules for `fetch_error`

* **Implicit Binding:** The block automatically binds the unwrapped error to the implicit keyword `error`, allowing easy propagation (`return Err(error)`).
* **Multiple Matching:** The `OR` keyword allows routing multiple error variants to the same handler (`error_type A OR B`). Single-statement handlers use `:`, while multi-statement handlers use `{ }`.
* **The `fallback` Keyword:** Used to yield a valid replacement value to the assignment, resolving the divergent control flow back to the main path.
* **Exhaustiveness & Initialization:** The compiler's Semantic Analyzer (Sema) enforces that every `error_type` branch must terminate by either assigning a value via `fallback`, exiting the function via `return`, or halting via `panic`.

---

## 2. Empty States and `Option<T>`

Allowing a variable to hold "nothing" without a structural tag causes CDMM drop-walks to read garbage memory and segfault. To represent a value that might safely be empty, Nirqoba encourages to use the `Option<T>` enum.

```nirqoba
let Option<Config> file_res = attempt file.read("config.json") fetch_error {
    error_type FileDoesNotExist: fallback Option.Some(Config.default()); 
        
    error_type default{
        print("Error reading config, proceeding without one.");
        fallback Option.None; 
    }
        
};

```

An `Option.None` is a valid, allocated enum variant. When CDMM encounters it, the auto-generated drop-walk reads the `None` tag and safely skips attempting to free internal fields.

---

## 3. Accessing `Option<T>` Values

Extracting the payload from an `Option` relies on pattern matching. The compiler guarantees that a developer can never access the inner memory of an `Option` without proving the `Some` tag is present.

### A. The Ergonomic Path: The `is` Operator

The standard, highly readable approach for executing logic only on the "happy path." The compiler safely extracts the payload and binds it to a local variable for the duration of the `if` block.

```nirqoba
if (file_res is Option.Some(Config conf)) {
    // 'conf' is safely extracted and ready to use
    server.start(conf);
} else {
    print("Error"); //This should be guaranteed to run in case of Option.None
}

```

### B. The Confident Path: Standard Library Unwrapping

For streamlined assignments, the `Option` class provides built-in resolution methods that utilize the `switch` engine under the hood.

```nirqoba
// Safely extracts the config, or provides a default if None
let Config final_conf = file_res.unwrap_or(Config.default());

// Force-unwrap: Panics immediately if the value is Option.None.
// Use only when logically proven that the value exists.
let Config forced_conf = file_res.unwrap();

```

### C. The Strict Path: Exhaustive `switch`

Used when divergent control flow is required for both the populated and empty states.

```nirqoba
switch (file_res) {
    case Option.Some(Config conf):
        server.start(conf);
   ...
}

```
## 4. Grouped Actions: The `attempt` Block

When executing a sequence of operations where multiple steps can fail, Nirqoba provides the `attempt { ... }` block. This serves a similar structural purpose to `try { ... }` in exception-based languages (like Java or C++), but it forces failure points to remain explicitly visible, preserves strict linear control flow, and guarantees deterministic CDMM cleanup without stack unwinding.

### A. Core Philosophy: No Invisible Breakages

In traditional exception models, any function call inside a `try` block might throw an error invisibly. In Nirqoba, operations that return a `Result<T, E>` inside a grouped block **must still be prefixed with the `attempt` keyword**.

This provides a visual guarantee to the developer: if a line does not have `attempt`, it is mathematically impossible for that line to trigger the `fetch_error` handler.

### B. Statement Blocks (Side-Effect Grouping)

Used for executing sequential steps that perform actions but do not yield a final value to a variable.

```nirqoba
attempt {
    // 1. Point of failure: If this fails, execution jumps to fetch_error.
    attempt parse_resource(); 
    
    // 2. Safe allocation: Cannot trigger an error jump.
    let CustomsRes ccr = CustomsRes.new(); 
    
    // 3. Nested points of failure are perfectly valid.
    attempt SchemaUtils.append(attempt ccr.fetch_data());

} fetch_error {
    
    error_type ParseError:
        print("Failed to parse the resource.");
        // No 'fallback' needed for statement blocks. 
        // Execution simply exits the handler and continues below.

    error_type NetworkError OR FileCorrupted:
        return Err(error); // Propagate the implicitly bound 'error' upward
        
    error_type default:
        panic("Critical failure during CustomsRes processing: " + error.message());
}

// Execution continues here smoothly if no errors occurred, 
// or if an error was handled without returning/panicking.
server.start();

```

### C. Expression Blocks (Grouped Assignments)

Because Nirqoba is an expression-oriented language, an entire `attempt` block can evaluate to a value and be assigned to a variable.

* **`resolve`**: Used inside the successful path of the block to pass the final computed value out to the assignment.
* **`fallback`**: Used inside the `fetch_error` block to provide a replacement value if the block fails.

```nirqoba
// The compiler requires both the 'resolve' and all 'fallback' paths 
// to evaluate to the same type (or automatically coerces them).
let string final_data = attempt {
    attempt parse_resource();
    let CustomsRes ccr = CustomsRes.new();
    
    // Yield the successful string out of the block to 'final_data'
    resolve attempt ccr.fetch_data(); 
    
} fetch_error {
    error_type NetworkError:
        fallback "OFFLINE_CACHE_DATA"; 
        
    error_type default:
        fallback "DEFAULT_DATA"; 
};

```

### D. Scope, Lifetimes, & CDMM Safety (Under the Hood)

The most critical advantage of the `attempt` block over C++ `try/catch` is how it interacts with memory.

1. **Context-Aware Routing:** When the compiler encounters an `attempt <expr>` *outside* a block, a failure returns from the entire function. When it encounters it *inside* an `attempt { ... }` block, the compiler rewrites the failure to perform a fast, local `goto` jump to the attached `fetch_error` block instead.
2. **Predictable Teardown (Drop-Walks):** Memory is tracked sequentially line-by-line. If `ccr.fetch_data()` fails in the example above, the compiler knows exactly which local variables have been initialized up to that exact line.
* It injects the CDMM drop-walk to free `ccr` *before* the jump to `fetch_error` occurs.
* There are no memory leaks, no dangling resources, and no massive LLVM `invoke/landingpad` overhead.



### E. Nested Blocks and Error Bubbling

`attempt` blocks can be nested. If an inner block fails and its `fetch_error` handler uses `return Err(error)`, that return exits the *entire function*, skipping the outer block completely.

If you want an inner block to bubble an error up to the *outer* block's `fetch_error` handler instead of returning from the function, you explicitly `attempt` the inner block itself:

```nirqoba
attempt {
    // If the inner block fails and does not recover, it throws to the outer block
    let string data = attempt {
        resolve attempt fragile_network_call();
    } fetch_error {
        error_type Timeout: 
            fallback "CACHE"; // Inner block recovers! Outer block keeps running.
        error_type default:
            return Err(error); // This exits the ENTIRE function.
    };
    
} fetch_error {
    // Handles errors only from the outer scope
};

```

### F. Strict Control Flow Restrictions

To maintain absolute determinism in the compiler's semantic analysis, Nirqoba enforces the following rules inside an `attempt { ... }` block:

1. **No `goto` crossing:** You cannot `goto` into or out of an `attempt` block or a `fetch_error` block.
2. **`return` semantics:** Using `return` anywhere inside the `attempt` body or the `fetch_error` body immediately terminates the enclosing function, not just the block.
3. **Completion guarantees:** In an Expression Block (assignment), the compiler statically verifies that every possible path either reaches a `resolve`, hits a `fallback`, executes a `return`, or calls `panic()`. Uninitialized memory is mathematically impossible.