# CS-MemViz | Memory & Data Structure Visualizer 

**CS-MemViz** is an educational memory leak debugger and visualizer built specifically for computer science students at the Department of Informatics and Telecommunications, University of Thessaly (DIT UTH). 

Transitioning from basic programming to pointers and dynamic data structures can be challenging. CS-MemViz bridges this gap by providing a real-time, visual representation of what is actually happening inside the heap. 

##  Features

The project is divided into two main tracking modules tailored to the university curriculum:

*   **1st Year (Pointers):** Tracks specific pointer variables, showing exactly what address they hold, what value lives at that address, and when they point to `NULL`.
*   **2nd Year (Data Structures):** Automatically intercepts `malloc` and `free` to track heap allocations. It detects memory leaks and draws your **linked lists** (singly, doubly, circular) and **binary trees** using the real `next` / `left` / `right` pointers, with the value and address of every node.
*   **Works on any `.c` file:** Open a file from any folder. The app compiles it, adds the trackers by itself and runs it.
*   **Saved runs:** Every program keeps its own result, so you can switch between, for example, a linked list and a binary tree.
*   **ImGui Visualizer:** A graphical interface built with Dear ImGui and DirectX 11 that draws your memory like a diagram on squared paper.

---

##  How It Works

CS-MemViz operates using a two-part system:
1. **The Trackers (C Headers):** Lightweight header files that the app adds to the student's code when it compiles it. These headers use macros to override standard memory functions or track pointers, logging operations to a `.csv` file in `%LOCALAPPDATA%\CS-MemViz\logs`, one per program.
2. **The Visualizer (C++ App):** A standalone GUI application that reads the generated `.csv` files and translates them into an interactive drawing.

---

##  Getting Started

### Prerequisites
* **OS:** Windows (the visualizer relies on the Win32 API and DirectX 11).
* **Compiler:** `gcc` / `g++` from [MSYS2](https://www.msys2.org/), in your `PATH`. Visual Studio is not required.

### 1. Start the app

**In VS Code:** open the `CS-MemViz` folder and press `Ctrl+Shift+B`. The first build takes about 20 seconds.

**In a terminal:**
```
visualizer\build.bat
build\CS_MemViz.exe
```

**In Visual Studio (optional):** open `source/repos/CS_MemViz/CS_MemViz.slnx` and run it.

To use the app on another PC, copy `CS_MemViz.exe` together with the `tracker` folder next to it. That PC still needs `gcc`.

### 2. Open your program

Click **Open C file** and choose your `.c` file (hold `Ctrl` to select several files of the same program). You do not need to add an `#include` or copy anything.

The program runs in its own console window, so `scanf` works. The drawing updates by itself. Running the same program again replaces its old result; other programs keep theirs.

### 3. Without the "Open C file" button

If you compile your program yourself, copy the tracker header next to it and include it. The app shows the run automatically.

#### First Year: Pointer Tracking
To take snapshots of a pointer's state, include `tracker1st.h` as the **last** include in your C file, and use the `TRACK_PTR()` macro.

```c
#include <stdio.h>
#include <stdlib.h>
#include "tracker1st.h" // MUST be the last include

int main() {
    int x = 10;
    int *p = &x;
    
    // Take a snapshot of pointer 'p'
    TRACK_PTR(p); 

    return 0;
}
```

### Second Year: Data Structures
To track **malloc**, **calloc**, **realloc** and **free** automatically, simply include `tracker2nd.h` as the last include of every `.c` file. You do not need to change how you write your code, the tracker intercepts standard memory allocations behind the scenes.
```c
#include <stdio.h>
#include <stdlib.h>
#include "tracker2nd.h" // MUST be the last include

typedef struct Node {
    int data;
    struct Node *next;
} Node;

int main() {
    // This malloc is automatically tracked!
    Node *first_node = (Node *)malloc(sizeof(Node));
    first_node->data = 42;
    first_node->next = NULL;

    // Forgetting to free(first_node) will be caught by the visualizer
    return 0;
}
```


Binary trees work the same way, see `tracker/test_tree.c` for a complete example.

Good to know:
* The log is saved on every `malloc` / `free`, when the program ends and when it crashes. To save it at any other moment (for example, before a menu waits for input), call `MEMVIZ_SNAPSHOT();`.
* New memory is filled with `0xCD` bytes, so a pointer you forgot to set is shown as **not set**.
* Lists and trees are recognised by how their nodes point to each other. If the guess is wrong, choose the right one under **Show as**.
* The value shown in a node is a guess from its first field, because the log does not know the field types.

### Screenshots

![Binary tree](visual_pic/binary_tree.png)
*A binary search tree that was never freed, with one node selected.*

![Doubly linked list](visual_pic/doubly_linked_list.png)
*A doubly linked list where one `prev` was forgotten.*

![Pointers](visual_pic/pointers.png)
*Pointers, one step for every `TRACK_PTR`.*
