"""Run the client's settings code with a fake clock and a private app folder."""
from pathlib import Path
import subprocess
import tempfile

runtime = Path(__file__).resolve().parents[1] / "sdk/runtime"
source = (runtime / "client.c").read_text()
settings = source[source.index("// ---- settings ----"):source.index("static int g_codest;")]
harness = r'''
#include <assert.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "phone.h"
#define DIR "."
static double now = 1;
double phone_now(void) { return now; }
SETTINGS
static void *worker(void *key) {
    for (int i = 0; i < 500; i++) {
        assert(!phone_pref_set_int(key, i));
        assert(phone_pref_int(key, -1) == i);
    }
    return NULL;
}
int main(int argc, char **argv) {
    char buf[32];
    if (argc > 1) {
        assert(phone_pref_int("volume", 0) == -8);
        phone_pref_text("station", buf, sizeof buf, "");
        assert(!strcmp(buf, "a=b c"));
        assert(phone_pref_int("a", 0) == 499 && phone_pref_int("b", 0) == 499);
        return 0;
    }
    assert(phone_pref_int("volume", 9) == 9);
    assert(phone_pref_int("bad", 7) == 7);
    phone_pref_text("missing", buf, 4, "hello"); assert(!strcmp(buf, "hel"));
    assert(phone_pref_set_text("a=b", "x") == -1);
    assert(phone_pref_set_text("a", "b\nc") == -1);
    assert(!phone_pref_set_int("volume", 4));
    now = 1.4; assert(!phone_pref_set_int("volume", -8));
    assert(!prefs_flush(1.6, 0));
    assert(!rename(PREF_FILE, "before"));
    assert(!prefs_flush(2, 0) && !access(PREF_FILE, F_OK));
    assert(!phone_pref_set_text("station", "a=b c"));
    pthread_t a, b;
    assert(!pthread_create(&a, NULL, worker, "a"));
    assert(!pthread_create(&b, NULL, worker, "b"));
    pthread_join(a, NULL); pthread_join(b, NULL);
    assert(!phone_pref_save());
}
'''
with tempfile.TemporaryDirectory() as folder:
    work = Path(folder)
    exe = work / "settings"
    subprocess.run(["clang", "-pthread", "-I", str(runtime), "-x", "c", "-", "-o", str(exe)],
                   input=harness.replace("SETTINGS", settings), text=True, check=True)
    initial = "bad=42x\n"
    (work / "settings.txt").write_text(initial)
    subprocess.run([exe], cwd=work, check=True)
    assert (work / "before").read_text() == initial
    subprocess.run([exe, "reload"], cwd=work, check=True)
