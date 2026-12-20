n = 10;
a = 0;
b = 1;
i = 0;
while (i < n) {
    print a;
    t = a + b;
    a = b;
    b = t;
    i = i + 1;
}
