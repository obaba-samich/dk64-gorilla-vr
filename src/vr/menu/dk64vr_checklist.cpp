#include "dk64vr_checklist.h"

#include <cstdio>
#include <mutex>
#include <set>
#include <string>

#include "dk64vr_log.h"

namespace dk64vr::menu {

namespace {

struct Store {
    std::mutex m;
    std::string path;
    std::set<std::string> done;
};

Store &store() {
    static Store s;
    return s;
}

// Written whole each time (a few hundred bytes), through a temp file, so a crash never leaves
// half a list.
void saveLocked(Store &s) {
    if (s.path.empty()) {
        return;
    }
    const std::string tmp = s.path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (f == nullptr) {
        dk64vr_logf("checklist: could not write %s", tmp.c_str());
        return;
    }
    bool ok = true;
    for (const std::string &id : s.done) {
        ok = ok && (std::fprintf(f, "%s\n", id.c_str()) > 0);
    }
    ok = (std::fclose(f) == 0) && ok;
    if (!ok || (std::rename(tmp.c_str(), s.path.c_str()) != 0)) {
        std::remove(tmp.c_str());
        dk64vr_logf("checklist: could not save %s", s.path.c_str());
    }
}

}

void checklistLoad(const char *path) {
    Store &s = store();
    std::scoped_lock lock(s.m);
    s.path = (path != nullptr) ? path : "";
    s.done.clear();
    FILE *f = s.path.empty() ? nullptr : std::fopen(s.path.c_str(), "rb");
    if (f == nullptr) {
        return;
    }
    char line[64];
    while (std::fgets(line, sizeof(line), f) != nullptr) {
        std::string id(line);
        while (!id.empty() && ((id.back() == '\n') || (id.back() == '\r') || (id.back() == ' '))) {
            id.pop_back();
        }
        for (int i = 0; i < kChecklistCount; i++) {
            if (id == kChecklist[i].id) {
                s.done.insert(id);   // only ids the list still has
            }
        }
    }
    std::fclose(f);
    dk64vr_logf("checklist: %d of %d done (%s)", int(s.done.size()), kChecklistCount, s.path.c_str());
}

bool checklistDone(const char *id) {
    Store &s = store();
    std::scoped_lock lock(s.m);
    return (id != nullptr) && (s.done.count(id) != 0);
}

void checklistSet(const char *id, bool done) {
    if (id == nullptr) {
        return;
    }
    Store &s = store();
    std::scoped_lock lock(s.m);
    const bool was = s.done.count(id) != 0;
    if (was == done) {
        return;
    }
    if (done) {
        s.done.insert(id);
    } else {
        s.done.erase(id);
    }
    saveLocked(s);
}

void checklistClear() {
    Store &s = store();
    std::scoped_lock lock(s.m);
    s.done.clear();
    saveLocked(s);
}

int checklistDoneCount() {
    Store &s = store();
    std::scoped_lock lock(s.m);
    return int(s.done.size());
}

}
