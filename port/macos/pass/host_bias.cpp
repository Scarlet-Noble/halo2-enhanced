/* port/macos/pass/host_bias.cpp adapts the port's native Mac C code to the game's addresses and calling conventions.
 * build_host.py loads the pass with clang -fpass-plugin. Start at run. It assigns shared variables their places in the
 * window, connects names to the game's image, defers constructors and adjusts how functions receive arguments.
 *
 * The game hands the host 4-byte addresses. macOS maps nothing below 4 GB in a 64-bit program. For memory accesses
 * the pass adds the window's base to addresses below 4 GB. It leaves the host's own addresses alone.
 * For indirect calls and pointer arguments to outside code, it also leaves values below least_address alone.
 * Small values can stand for actions such as signal handlers. Direct calls to dlsym and dlclose keep their
 * library handles unchanged. */
#include "llvm/ADT/DenseMap.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/NoFolder.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Plugins/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include <algorithm>
#include <fstream>
#include <map>
#include "guest_bias.h"

using namespace llvm;

namespace {
/* Only calls use this lower limit. The range test for memory accesses starts at zero. */
const uint64_t least_address = 0x10000;

struct HostBiasPass : PassInfoMixin<HostBiasPass> {
    /* Translate each base pointer once, where it is defined, and reuse it for fields, elements and loop steps.
       Rebuilding offsets from a base defined before a loop keeps its test outside the loop. This works because
       an object and its parts lie on the same side of 4 GB. A game object fits in the window and the host
       has nothing below 4 GB. */
    struct Moved {
        Function &f;
        DenseMap<Value *, Value *> done{};

        /* Unsigned subtraction wraps below least, so one comparison tests least <= value < 4 GB. */
        static Value *translate_if_in_range(IRBuilder<NoFolder> &b, Value *pointer, uint64_t least) {
            Value *value = b.CreatePtrToInt(pointer, b.getInt64Ty());
            Value *low = b.CreateICmpULT(b.CreateSub(value, b.getInt64(least)), b.getInt64(0x100000000ULL - least));
            Value *moved = b.CreateIntToPtr(b.CreateOr(value, b.getInt64(GUEST_BIAS)), pointer->getType());
            return b.CreateSelect(low, moved, pointer);
        }

        Value *of(Value *pointer) {
            /* Reuse a translation, including one still being built for a loop. */
            auto found = done.find(pointer);
            if (found != done.end())
                return found->second;
            /* Stack allocations and named objects already have full host addresses. */
            if (isa<AllocaInst>(pointer) || isa<GlobalValue>(pointer))
                return done[pointer] = pointer;
            /* LLVM's getelementptr computes a field or element address without reading memory. */
            if (auto *gep = dyn_cast<GetElementPtrInst>(pointer)) {
                /* A loop's phi selects the initial pointer or the previous iteration's step. Record the
                   copied step before following its base so the copied phi can refer back to it. */
                auto *copy = cast<GetElementPtrInst>(gep->clone());
                copy->setNoWrapFlags(GEPNoWrapFlags::none());
                copy->insertAfter(gep->getIterator());
                done[pointer] = copy;
                copy->setOperand(0, of(gep->getPointerOperand()));
                return copy;
            }
            if (auto *phi = dyn_cast<PHINode>(pointer)) {
                PHINode *copy = PHINode::Create(phi->getType(), phi->getNumIncomingValues(), "", phi->getIterator());
                done[pointer] = copy; /* a loop comes back to it */
                for (unsigned i = 0; i < phi->getNumIncomingValues(); ++i)
                    copy->addIncoming(of(phi->getIncomingValue(i)), phi->getIncomingBlock(i));
                return copy;
            }
            /* Either choice can be a game pointer, so translate the alternatives separately. */
            if (auto *select = dyn_cast<SelectInst>(pointer)) {
                Value *yes = of(select->getTrueValue()), *no = of(select->getFalseValue());
                IRBuilder<NoFolder> b(select);
                return done[pointer] = b.CreateSelect(select->getCondition(), yes, no);
            }
            /* A single range test must be available to every use of this base pointer. */
            IRBuilder<NoFolder> b(f.getContext());
            if (auto *at = dyn_cast<Instruction>(pointer)) {
                auto place = at->getInsertionPointAfterDef();
                if (!place)
                    report_fatal_error("host-bias: a pointer with no one place after it");
                b.SetInsertPoint(*place);
                b.SetCurrentDebugLocation(at->getDebugLoc());
            } else {
                b.SetInsertPoint(f.getEntryBlock().getFirstNonPHIOrDbgOrAlloca());
            }
            return done[pointer] = translate_if_in_range(b, pointer, 0);
        }
    };

    /* Only pointers in LLVM's default address space can refer to game memory here. */
    static bool is_default_pointer(Value *value) {
        Type *type = value->getType();
        return type->isPointerTy() && type->getPointerAddressSpace() == 0;
    }

    /* Memory accesses in one function can share the same translated base. */
    static void access(Moved &moved, Use &use) {
        Value *pointer = use.get();
        if (!is_default_pointer(pointer))
            return;
        use.set(moved.of(pointer));
    }

    /* Test the actual pointer at a call because a small value can stand for a signal action. */
    static void translate_call_pointer(Instruction &at, Use &use, uint64_t least) {
        Value *pointer = use.get();
        if (!is_default_pointer(pointer))
            return;
        const Value *base = pointer->stripInBoundsOffsets();
        if (isa<AllocaInst>(base) || isa<GlobalValue>(base))
            return;
        IRBuilder<NoFolder> b(&at);
        use.set(Moved::translate_if_in_range(b, pointer, least));
    }

    /* Replace each shared variable with its address in the window. The loader copies any nonzero initial
       value there before it runs the other deferred constructors. */
    static void share(Module &m) {
        static const char *const names[] = {
#define SHARED(name) name,
#include "shared.h"
#undef SHARED
        };
        constexpr uint64_t shared_slot_bytes = 0x1000; // one slot per name, as in link_game.py
        uint64_t slot_address = GUEST_BIAS | SHARED_AT;
        for (const char *name : names) {
            /* LLVM can prefix an exact symbol name with byte 1 to suppress the platform's usual prefix. */
            GlobalVariable *g = m.getNamedGlobal(name);
            if (!g)
                g = m.getNamedGlobal(std::string("\1") + name);
            if (g) {
                Constant *slot = ConstantExpr::getIntToPtr(
                    ConstantInt::get(Type::getInt64Ty(m.getContext()), slot_address), g->getType());
                /* The shared slots start zeroed, so only nonzero initial values need a copy. */
                if (g->hasInitializer() && !g->getInitializer()->isNullValue()) {
                    Type *type = g->getValueType();
                    auto *initial_value = new GlobalVariable(m, type, true, GlobalValue::PrivateLinkage, g->getInitializer());
                    Function *copy = Function::Create(FunctionType::get(Type::getVoidTy(m.getContext()), false),
                                                      GlobalValue::InternalLinkage, "port_mac_share", m);
                    IRBuilder<> b(BasicBlock::Create(m.getContext(), "", copy));
                    b.CreateMemCpy(slot, MaybeAlign(16), initial_value, MaybeAlign(),
                                   m.getDataLayout().getTypeAllocSize(type));
                    b.CreateRetVoid();
                    appendToGlobalCtors(m, copy, 200);
                }
                g->replaceAllUsesWith(slot);
                g->eraseFromParent();
            }
            /* Even a name missing from this file occupies its slot in the game. */
            slot_address += shared_slot_bytes;
        }
    }

    /* Redirect references to declared game variables (?g_) and weak definitions in the port to their addresses
       in the game image. Only names in the address list qualify.
       build_host.py writes the list to the file named by HALO2_HOST_IMAGE_VARIABLES. Each line gives a name
       and an address. The image uses ~ in place of @.
       On Linux and Windows the linker replaces the port's weak definition with the game's definition.
       The Mac links the two programs separately. Without this step the port can keep its own empty variable
       or a function that does nothing. */
    static void use_image_symbols(Module &m) {
        const char *list = getenv("HALO2_HOST_IMAGE_VARIABLES");
        if (!list)
            return;
        std::ifstream file(list);
        std::map<std::string, uint64_t> addresses;
        std::string name;
        uint64_t address;
        while (file >> name >> address)
            addresses[name] = address;
        /* Match the spelling that link_game.py gives the image. */
        auto image_pointer = [&](GlobalValue &g) -> Constant * {
            std::string plain = g.getName().str();
            plain.erase(0, plain.find_first_not_of('\1'));
            std::replace(plain.begin(), plain.end(), '@', '~');
            auto found = addresses.find(plain);
            if (found == addresses.end())
                return nullptr;
            return ConstantExpr::getIntToPtr(
                ConstantInt::get(Type::getInt64Ty(m.getContext()), GUEST_BIAS | found->second), g.getType());
        };
        /* Keep the port's strong definitions even when the image uses the same name. */
        for (GlobalVariable &g : make_early_inc_range(m.globals())) {
            bool use_image = g.isDeclaration() ? g.getName().contains("?g_") : g.hasWeakLinkage();
            if (!use_image)
                continue;
            if (Constant *image = image_pointer(g)) {
                g.replaceAllUsesWith(image);
                g.eraseFromParent();
            }
        }
        /* For functions only weak definitions can give way to the image. */
        for (Function &f : make_early_inc_range(m)) {
            if (f.isDeclaration() || !f.hasWeakLinkage())
                continue;
            if (Constant *image = image_pointer(f)) {
                f.replaceAllUsesWith(image);
                f.eraseFromParent();
            }
        }
    }

    /* Defer this module's constructors because they may write into the image.
       The loader runs the copies of shared variables before the other deferred constructors. */
    static void defer_constructors(Module &m) {
        GlobalVariable *list = m.getNamedGlobal("llvm.global_ctors");
        if (!list || !list->hasInitializer())
            return;
        SmallVector<GlobalValue *, 8> kept;
        if (auto *entries = dyn_cast<ConstantArray>(list->getInitializer()))
            for (Use &entry : entries->operands()) {
                auto *fields = cast<ConstantStruct>(entry.get());
                auto *call = dyn_cast<Function>(fields->getOperand(1)->stripPointerCasts());
                if (!call)
                    continue;
                auto *pointer = new GlobalVariable(m, call->getType(), false, GlobalValue::PrivateLinkage, call);
                pointer->setSection(call->getName().starts_with("port_mac_share") ? "__DATA,port_first"
                                                                                 : "__DATA,port_ctors");
                kept.push_back(pointer);
            }
        /* Keep the new lists for the loader and remove the system's startup list. */
        list->eraseFromParent();
        appendToUsed(m, kept);
    }

    /* Removes assumptions about the upper bits of arguments to functions that other files can call.
       Apple's rules require the caller to fill those bits for a bool or a short. The game's ELF rules leave them
       unspecified. Report functions that may also need arguments on the stack, where the two rules differ. */
    static void adjust_arguments(Function &f) {
        if (f.isDeclaration() || f.hasLocalLinkage())
            return;
        unsigned words = 0, reals = 0;
        for (Argument &a : f.args()) {
            a.removeAttr(Attribute::ZExt);
            a.removeAttr(Attribute::SExt);
            (a.getType()->isFPOrFPVectorTy() ? reals : words)++;
        }
        /* Integer and floating-point arguments have separate sets of eight registers. */
        if (words > 8 || reals > 8)
            errs() << "many-arguments " << f.getName() << "\n";
    }

    PreservedAnalyses run(Module &m, ModuleAnalysisManager &) {
        /* Collect constructors after creating the functions that initialize shared variables. */
        share(m);
        use_image_symbols(m);
        defer_constructors(m);
        for (Function &f : m)
            adjust_arguments(f);
        for (Function &f : m) {
            if (f.isDeclaration())
                continue;
            /* List the instructions first so we skip the translations added during the walk. */
            SmallVector<Instruction *, 64> instructions;
            for (BasicBlock &block : f)
                for (Instruction &at : block)
                    instructions.push_back(&at);
            /* Reuse translations for memory accesses, including both ends of a copy. */
            Moved moved{f};
            for (Instruction *instruction : instructions) {
                Instruction &at = *instruction;
                if (isa<LoadInst>(at))
                    access(moved, at.getOperandUse(LoadInst::getPointerOperandIndex()));
                else if (isa<StoreInst>(at))
                    access(moved, at.getOperandUse(StoreInst::getPointerOperandIndex()));
                else if (isa<AtomicRMWInst>(at))
                    access(moved, at.getOperandUse(AtomicRMWInst::getPointerOperandIndex()));
                else if (isa<AtomicCmpXchgInst>(at))
                    access(moved, at.getOperandUse(AtomicCmpXchgInst::getPointerOperandIndex()));
                else if (auto *mem = dyn_cast<MemIntrinsic>(&at)) {
                    access(moved, mem->getArgOperandUse(0));
                    if (isa<MemTransferInst>(mem))
                        access(moved, mem->getArgOperandUse(1));
                } else if (auto *call = dyn_cast<CallBase>(&at)) {
                    if (call->isInlineAsm() || isa<IntrinsicInst>(call))
                        continue;
                    Function *direct = dyn_cast<Function>(call->getCalledOperand()->stripPointerCasts());
                    /* An indirect call can return a narrow game value with unspecified upper bits. */
                    if (!direct) {
                        call->removeRetAttr(Attribute::ZExt);
                        call->removeRetAttr(Attribute::SExt);
                        translate_call_pointer(at, call->getCalledOperandUse(), least_address);
                    }
                    /* Translate pointer arguments for indirect calls and for outside functions whose names
                       do not start with port_. These functions may run without this pass.
                       The first argument of a direct call to dlsym or dlclose is a library handle. The system
                       combines two addresses into it, so its upper half can be zero. */
                    bool handle = direct && (direct->getName() == "dlsym" || direct->getName() == "dlclose");
                    if (!direct || (direct->isDeclaration() && !direct->getName().starts_with("port_")))
                        for (unsigned i = handle ? 1 : 0; i < call->arg_size(); ++i)
                            translate_call_pointer(at, call->getArgOperandUse(i), least_address);
                }
            }
        }
        /* Check the rewritten functions before handing them back to the compiler. */
        for (Function &f : m)
            if (!f.isDeclaration() && verifyFunction(f, &errs()))
                report_fatal_error("host-bias: the pass left a function that is not right");
        return PreservedAnalyses::none();
    }
    static bool isRequired() { return true; }
};
}

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
    return {LLVM_PLUGIN_API_VERSION, "host-bias", "1", [](PassBuilder &pb) {
                pb.registerOptimizerLastEPCallback(
                    [](ModulePassManager &passes, OptimizationLevel, ThinOrFullLTOPhase) {
                        passes.addPass(HostBiasPass());
                    });
            }};
}
