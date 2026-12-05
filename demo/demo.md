# mkdn_wlx Test Document

This file exercises some features of the mkdn_wlx lister plugin.

## Text Formatting

This is a paragraph with **bold**, *italic*, ***bold italic***, and
~~strikethrough~~ text. There is also `inline code`.

Here's a link to [the mkdn_wlx GitHub repo][repo] and an autolink: https://example.com

## Footnotes

Here is a simple footnote[^1].

A footnote can also have multiple lines[^2].

## Image Link

![mkdn_wlx logo][logo]

## Headings Hierarchy

### Third Level

#### Fourth Level

## Code Blocks without Syntax Highlighting

### Python

```python
import os
from pathlib import Path

def fibonacci(n):
    """Calculate the nth Fibonacci number."""
    if n <= 1:
        return n
    a, b = 0, 1
    for _ in range(2, n + 1):
        a, b = b, a + b
    return b

# List comprehension
squares = [x ** 2 for x in range(10)]
result = fibonacci(42)
print(f"Result: {result}")
```

### C

```c
#include <stdio.h>
#include <stdlib.h>

typedef struct
{
    char* name;
    int   age;
} Person;

int main(int argc, char* argv[])
{
    Person* p = malloc(sizeof(Person));
    if (!p)
    {
        return 1;
    }
    p->name = "Alice";
    p->age = 30;
    printf("Name: %s, Age: %d\n", p->name, p->age);
    free(p);
    return 0;
}
```

## Blockquote

> This is a blockquote. It can contain **formatting** and `code`.
>
> It can also span multiple paragraphs.
>
> > And be nested.

## Table

| Language   | Type        | Year | Creator          |
|:---------- |:-----------:| ----:| ---------------- |
| C          | Compiled    | 1972 | Dennis Ritchie   |
| Python     | Interpreted | 1991 | Guido van Rossum |
| C#         | JIT         | 2000 | Anders Hejlsberg |
| Rust       | Compiled    | 2010 | Graydon Hoare    |

## Lists

### Unordered

- First item
- Second item with **bold**
  - Nested item
  - Another nested
- Third item

### Ordered

1. Step one
2. Step two
3. Step three

### Task List

- [x] Implement markdown parser
- [x] Implement IE host window
- [x] Add keyboard handling
- [ ] World domination

They can also be nested:

- [x] task 1
- [x] task 2
- [ ] task 3
    - [ ] task 3-1
    - [ ] task 3-2
    - [ ] task 3-3
- [ ] task 4
    - [ ]  task 4-1
    - [ ]  task 4-2

---

[^1]: My reference.
[^2]: To add line breaks, add 2 spaces or a `\` to the end of a line.\
This is a second line.


[repo]: https://github.com/RoccoMatano/mkdn_wlx
[logo]: https://raw.githubusercontent.com/RoccoMatano/mkdn_wlx/master/demo/mkdn_wlx.png

