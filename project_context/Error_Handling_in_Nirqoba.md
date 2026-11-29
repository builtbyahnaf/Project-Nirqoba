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