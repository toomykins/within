#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/value.h"

namespace within::vm {

struct SaveNode {
    uint32_t parent = 0;
    uint32_t at = 0;      // its place among its parent's kids
    uint32_t serial = 0;  // changes each time the id is given out again; 0 when it is free
    bool asked = false;   // made by a `>>` that found nothing: not for the file
    Value name;
    std::string data;
    std::vector<uint32_t> kids;
};

// A node that may be gone by the time it is used again.
struct SaveRef {
    uint32_t id = 0, serial = 0;
};

// What every /savefile open on one file shares.
struct SaveTree {
    std::vector<SaveNode> nodes;
    std::vector<uint32_t> freeIds;                 // the last one freed is the first one given out
    std::unordered_map<uint64_t, uint32_t> index;  // parent id << 32 | name id
    uint32_t serials = 0;
    uint16_t version = 0, build = 0;
    uint32_t need = 295;
    uint16_t needBuild = 0;
    bool readOnly = false, dirty = false;
    std::string disk;  // the file, or empty

    SaveTree();
    bool alive(SaveRef r) const { return r.id < nodes.size() && r.serial && nodes[r.id].serial == r.serial; }
    SaveRef ref(uint32_t id) const { return {id, nodes[id].serial}; }
};

struct SaveWriting;
struct SaveReading;

struct SaveStore {
    std::shared_ptr<SaveTree> tree;  // null once the file was deleted
    std::string path;                // as the world wrote it
    SaveRef cwd;
    size_t pos = 0;       // where `F << v` and `F >> v` are in the bytes of cwd
    bool toRead = false;  // the last of them was `>>`: a `<<` starts over, as a `>>` after a `<<` does
    Value dirView;        // the list F.dir gave, and the names it held: the world edits the directory through it
    SaveRef dirNode;
    std::vector<Value> dirNames;
    SaveWriting* writing = nullptr;  // the `<<` or `>>` under way, which Write() and Read() go on with
    SaveReading* reading = nullptr;
};

}  // namespace within::vm
