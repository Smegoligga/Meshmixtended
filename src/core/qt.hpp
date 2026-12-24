#pragma once
// The few Qt 5.9.3 entry points Meshmixer ships with, called by their exported names (MSVC x64 ABI).
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace qt {

struct Object;  // any QObject/QWidget; only ever handled by pointer
struct MetaObject;

namespace detail {
inline FARPROC Find(const char* name) {
    static const HMODULE modules[] = {GetModuleHandleW(L"Qt5Core.dll"), GetModuleHandleW(L"Qt5Gui.dll"), GetModuleHandleW(L"Qt5Widgets.dll")};
    for (HMODULE m : modules) if (m) if (FARPROC p = GetProcAddress(m, name)) return p;
    return nullptr;
}
inline bool g_missing = false;
}  // namespace detail

template <class Signature> struct Import;
template <class R, class... A> struct Import<R(A...)> {
    explicit Import(const char* name) : call(reinterpret_cast<R (*)(A...)>(reinterpret_cast<void*>(detail::Find(name)))) { if (!call) detail::g_missing = true; }
    R operator()(A... a) const { return call(a...); }
    R (*call)(A...);
};

inline void* Allocate(size_t size) {  // Qt frees these with the shared CRT heap
    static const auto alloc = reinterpret_cast<void* (*)(size_t, size_t)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "calloc")));
    return alloc(1, size);
}

struct Api {
    Import<void*(void*, const wchar_t*, int)> stringNew{"??0QString@@QEAA@PEBVQChar@@H@Z"};
    Import<void(void*)> stringFree{"??1QString@@QEAA@XZ"};
    Import<void*(void*, const void*)> variantNew{"??0QVariant@@QEAA@AEBVQString@@@Z"};
    Import<void(void*)> variantFree{"??1QVariant@@QEAA@XZ"};
    Import<void(const Object*, const void*, const MetaObject*, void*, int)> findChildren{"?qt_qFindChildren_helper@@YAXPEBVQObject@@AEBVQString@@AEBUQMetaObject@@PEAV?$QList@PEAX@@V?$QFlags@W4FindChildOption@Qt@@@@@Z"};
    Import<void(void*)> listFree{"?dispose@QListData@@SAXPEAUData@1@@Z"};
    Import<bool(const Object*, const char*)> inherits{"?inherits@QObject@@QEBA_NPEBD@Z"};
    Import<void*(void*, const Object*, void**, const Object*, void**, void*, int, const int*, const MetaObject*)> connect{"?connectImpl@QObject@@CA?AVConnection@QMetaObject@@PEBV1@PEAPEAX01PEAVQSlotObjectBase@QtPrivate@@W4ConnectionType@Qt@@PEBHPEBU3@@Z"};
    Import<void(void*)> connectionFree{"??1Connection@QMetaObject@@QEAA@XZ"};
    Import<void*(void*)> topLevelWidgets{"?topLevelWidgets@QApplication@@SA?AV?$QList@PEAVQWidget@@@@XZ"};
    Import<Object*()> focusWidget{"?focusWidget@QApplication@@SAPEAVQWidget@@XZ"};
    Import<void(Object*)> buttonClick{"?click@QAbstractButton@@QEAAXXZ"};
    Import<Object*()> activeModal{"?activeModalWidget@QApplication@@SAPEAVQWidget@@XZ"};
    Import<void(Object*)> update{"?update@QWidget@@QEAAXXZ"};
    Import<bool(const Object*)> isVisible{"?isVisible@QWidget@@QEBA_NXZ"};
    Import<void*(void*, Object*, int)> widgetNew{"??0QWidget@@QEAA@PEAV0@V?$QFlags@W4WindowType@Qt@@@@@Z"};
    Import<void*(void*, Object*)> vboxNew{"??0QVBoxLayout@@QEAA@PEAVQWidget@@@Z"};
    Import<void*(void*)> hboxNew{"??0QHBoxLayout@@QEAA@XZ"};
    Import<void(Object*, Object*, int, int)> boxAddWidget{"?addWidget@QBoxLayout@@QEAAXPEAVQWidget@@HV?$QFlags@W4AlignmentFlag@Qt@@@@@Z"};
    Import<void(Object*, Object*, int)> boxAddLayout{"?addLayout@QBoxLayout@@QEAAXPEAVQLayout@@H@Z"};
    Import<void*(void*, Object*)> lineEditNew{"??0QLineEdit@@QEAA@PEAVQWidget@@@Z"};
    Import<void(Object*, const void*)> placeholder{"?setPlaceholderText@QLineEdit@@QEAAXAEBVQString@@@Z"};
    Import<void*(const Object*, void*)> lineEditText{"?text@QLineEdit@@QEBA?AVQString@@XZ"};
    Import<void*(void*, const void*, Object*)> buttonNew{"??0QPushButton@@QEAA@AEBVQString@@PEAVQWidget@@@Z"};
    Import<void*(void*, const void*, Object*, int)> labelNew{"??0QLabel@@QEAA@AEBVQString@@PEAVQWidget@@V?$QFlags@W4WindowType@Qt@@@@@Z"};
    Import<void(Object*, const void*)> labelText{"?setText@QLabel@@QEAAXAEBVQString@@@Z"};
    Import<void*(void*, Object*)> keyEditNew{"??0QKeySequenceEdit@@QEAA@PEAVQWidget@@@Z"};
    Import<void*(const Object*, void*)> keyEditValue{"?keySequence@QKeySequenceEdit@@QEBA?AVQKeySequence@@XZ"};
    Import<void(Object*)> keyEditClear{"?clear@QKeySequenceEdit@@QEAAXXZ"};
    Import<int(const void*, unsigned)> sequenceAt{"??AQKeySequence@@QEBAHI@Z"};
    Import<void(void*)> sequenceFree{"??1QKeySequence@@QEAA@XZ"};
    Import<void*(void*, Object*)> treeNew{"??0QTreeWidget@@QEAA@PEAVQWidget@@@Z"};
    Import<void(Object*, int)> treeColumns{"?setColumnCount@QTreeWidget@@QEAAXH@Z"};
    Import<Object*(const Object*)> treeHeader{"?headerItem@QTreeWidget@@QEBAPEAVQTreeWidgetItem@@XZ"};
    Import<Object*(const Object*)> treeCurrent{"?currentItem@QTreeWidget@@QEBAPEAVQTreeWidgetItem@@XZ"};
    Import<void(Object*, int, int)> treeColumnWidth{"?setColumnWidth@QTreeView@@QEAAXHH@Z"};
    Import<void(Object*, bool)> treeRootDecorated{"?setRootIsDecorated@QTreeView@@QEAAX_N@Z"};
    Import<void(Object*, bool)> treeAlternating{"?setAlternatingRowColors@QAbstractItemView@@QEAAX_N@Z"};
    Import<void*(void*, Object*, int)> itemNew{"??0QTreeWidgetItem@@QEAA@PEAVQTreeWidget@@H@Z"};
    Import<void(Object*, int, int, const void*)> itemSetData{"?setData@QTreeWidgetItem@@UEAAXHHAEBVQVariant@@@Z"};
    Import<void(Object*, bool)> itemSetHidden{"?setHidden@QTreeWidgetItem@@QEAAX_N@Z"};
    Import<int(const Object*)> tabCount{"?count@QTabWidget@@QEBAHXZ"};
    Import<void*(const Object*, void*, int)> tabText{"?tabText@QTabWidget@@QEBA?AVQString@@H@Z"};
    Import<int(Object*, Object*, const void*)> addTab{"?addTab@QTabWidget@@QEAAHPEAVQWidget@@AEBVQString@@@Z"};
    Import<void*(const Object*, void*)> styleSheet{"?styleSheet@QWidget@@QEBA?AVQString@@XZ"};
    Import<void(Object*, const void*)> setStyleSheet{"?setStyleSheet@QWidget@@QEAAXAEBVQString@@@Z"};
    Import<void*(const Object*, void*)> actionText{"?text@QAction@@QEBA?AVQString@@XZ"};
    Import<void(Object*, const void*)> setActionText{"?setText@QAction@@QEAAXAEBVQString@@@Z"};
    Import<void*(const Object*, void*)> windowTitle{"?windowTitle@QWidget@@QEBA?AVQString@@XZ"};
    Import<void(Object*, const void*)> setWindowTitle{"?setWindowTitle@QWidget@@QEAAXAEBVQString@@@Z"};
    Import<void*(const Object*, void*)> labelTextOf{"?text@QLabel@@QEBA?AVQString@@XZ"};
    Import<void*(const Object*, void*)> buttonText{"?text@QAbstractButton@@QEBA?AVQString@@XZ"};
    Import<void(Object*, const void*)> setButtonText{"?setText@QAbstractButton@@QEAAXAEBVQString@@@Z"};
    Import<bool(const Object*)> actionEnabled{"?isEnabled@QAction@@QEBA_NXZ"};
    Import<bool(const Object*)> actionSeparator{"?isSeparator@QAction@@QEBA_NXZ"};
    Import<void(Object*, int)> actionActivate{"?activate@QAction@@QEAAXW4ActionEvent@1@@Z"};
    Import<Object*(const Object*)> viewModel{"?model@QAbstractItemView@@QEBAPEAVQAbstractItemModel@@XZ"};
    Import<void(Object*, const void*)> viewSetCurrent{"?setCurrentIndex@QAbstractItemView@@QEAAXAEBVQModelIndex@@@Z"};
    int* mouseButtons = static_cast<int*>(Signal("?mouse_buttons@QGuiApplicationPrivate@@2V?$QFlags@W4MouseButton@Qt@@@@A"));

    Import<void*(void*)> pixmapNew{"??0QPixmap@@QEAA@XZ"};
    Import<bool(void*, const void*, unsigned, const char*, int)> pixmapLoad{"?loadFromData@QPixmap@@QEAA_NPEBEIPEBDV?$QFlags@W4ImageConversionFlag@Qt@@@@@Z"};
    Import<void*(void*, const void*)> iconNew{"??0QIcon@@QEAA@AEBVQPixmap@@@Z"};
    Import<void(const void*)> setAppIcon{"?setWindowIcon@QApplication@@SAXAEBVQIcon@@@Z"};
    Import<void(Object*, const void*)> setWidgetIcon{"?setWindowIcon@QWidget@@QEAAXAEBVQIcon@@@Z"};

    const MetaObject* widgetMeta = Meta("?staticMetaObject@QWidget@@2UQMetaObject@@B");
    const MetaObject* tabWidgetMeta = Meta("?staticMetaObject@QTabWidget@@2UQMetaObject@@B");
    const MetaObject* pushButtonMeta = Meta("?staticMetaObject@QPushButton@@2UQMetaObject@@B");
    const MetaObject* buttonMeta = Meta("?staticMetaObject@QAbstractButton@@2UQMetaObject@@B");
    const MetaObject* lineEditMeta = Meta("?staticMetaObject@QLineEdit@@2UQMetaObject@@B");
    const MetaObject* keyEditMeta = Meta("?staticMetaObject@QKeySequenceEdit@@2UQMetaObject@@B");
    const MetaObject* listViewMeta = Meta("?staticMetaObject@QListView@@2UQMetaObject@@B");
    const MetaObject* labelMeta = Meta("?staticMetaObject@QLabel@@2UQMetaObject@@B");
    const MetaObject* actionMeta = Meta("?staticMetaObject@QAction@@2UQMetaObject@@B");
    void* buttonClicked = Signal("?clicked@QAbstractButton@@QEAAX_N@Z");
    void* lineEditChanged = Signal("?textChanged@QLineEdit@@QEAAXAEBVQString@@@Z");
    void* keyEditFinished = Signal("?editingFinished@QKeySequenceEdit@@QEAAXXZ");

    static const MetaObject* Meta(const char* name) { return static_cast<const MetaObject*>(Signal(name)); }
    static void* Signal(const char* name) {
        void* p = reinterpret_cast<void*>(detail::Find(name));
        if (!p) detail::g_missing = true;
        return p;
    }
};
inline const Api* g_api = nullptr;
inline bool Load() {
    static const Api api;
    g_api = &api;
    return !detail::g_missing;
}

class String {  // QString
public:
    explicit String(std::wstring_view s) { g_api->stringNew(&d_, s.data(), int(s.size())); }
    explicit String(std::nullptr_t) { g_api->stringNew(&d_, nullptr, -1); }
    template <class Fill> static std::wstring Read(Fill fill) {  // fill(void* uninitialised QString)
        void* raw = nullptr;
        fill(&raw);
        struct Data { int ref, size; unsigned alloc; long long offset; };
        const auto* d = static_cast<const Data*>(raw);
        std::wstring out(reinterpret_cast<const wchar_t*>(reinterpret_cast<const char*>(d) + d->offset), size_t(d->size));
        g_api->stringFree(&raw);
        return out;
    }
    static std::wstring Copy(const void* qstring) {
        struct Data { int ref, size; unsigned alloc; long long offset; };
        const auto* d = *static_cast<const Data* const*>(qstring);
        return {reinterpret_cast<const wchar_t*>(reinterpret_cast<const char*>(d) + d->offset), size_t(d->size)};
    }
    ~String() { g_api->stringFree(&d_); }
    String(const String&) = delete;
    String& operator=(const String&) = delete;
    const void* get() const { return &d_; }
private:
    void* d_ = nullptr;
};

struct ListData { int ref, alloc, begin, end; void* items[1]; };  // QListData::Data
inline std::vector<Object*> TakeList(ListData* d) {
    std::vector<Object*> out;
    for (int i = d->begin; i < d->end; ++i) out.push_back(static_cast<Object*>(d->items[i]));
    if (d->ref != -1 && InterlockedDecrement(reinterpret_cast<LONG*>(&d->ref)) == 0) g_api->listFree(d);
    return out;
}
inline std::vector<Object*> TopLevel() {
    ListData* list = nullptr;
    g_api->topLevelWidgets(&list);
    return TakeList(list);
}
inline std::vector<Object*> Children(const Object* parent, const MetaObject* type) {
    // Start from Qt's shared empty list, as QList's constructor does.
    static ListData* const empty = static_cast<ListData*>(Api::Signal("?shared_null@QListData@@2UData@1@B"));
    ListData* list = empty;
    const String any(nullptr);  // a null name matches every child
    g_api->findChildren(parent, any.get(), type, &list, 1);
    return list == empty ? std::vector<Object*>{} : TakeList(list);
}

// QtPrivate::QSlotObjectBase
struct Slot {
    LONG ref = 1;
    void (*impl)(int which, Slot* self, Object* receiver, void** args, bool* result);
    std::function<void()> call;
};
inline void Connect(Object* sender, void* signal, const MetaObject* senderType, Object* context, std::function<void()> call) {
    auto* slot = new Slot{1, [](int which, Slot* self, Object*, void**, bool*) {
        if (which == 0) delete self;
        else if (which == 1) self->call();
    }, std::move(call)};
    void* connection = nullptr;
    void* signalPointer = signal;
    g_api->connect(&connection, sender, &signalPointer, context, nullptr, slot, 0, nullptr, senderType);
    g_api->connectionFree(&connection);
}

inline Object* Make(void* made) { return static_cast<Object*>(made); }
inline void SetItemText(Object* item, int column, std::wstring_view text) {
    const String s(text);
    alignas(8) char variant[24];
    g_api->variantNew(variant, s.get());
    g_api->itemSetData(item, column, 0, variant);
    g_api->variantFree(variant);
}

struct ModelIndex { int row, column; uintptr_t id; const Object* model; };
// QAbstractItemModel virtuals, counted from Qt 5.9's header: 11 from QObject, then index, parent, sibling, rowCount.
inline int RowCount(const Object* model) {
    const ModelIndex root{-1, -1, 0, nullptr};
    return (*reinterpret_cast<int (***)(const Object*, const ModelIndex*)>(const_cast<Object*>(model)))[14](model, &root);
}
inline ModelIndex Index(const Object* model, int row) {
    const ModelIndex root{-1, -1, 0, nullptr};
    ModelIndex out{};
    (*reinterpret_cast<void* (***)(const Object*, ModelIndex*, int, int, const ModelIndex*)>(const_cast<Object*>(model)))[11](model, &out, row, 0, &root);
    return out;
}

}  // namespace qt
