// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/program.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <set>

#include "instruction.hpp"

namespace gamedata_recipes {

namespace {

constexpr std::uint8_t kInstructionStart = 1;
constexpr std::uint8_t kCovered = 2;

// MSVC aligns functions to 16 bytes and fills the gaps with int3.
constexpr std::uint64_t kFunctionAlignment = 16;
constexpr std::uint8_t kPaddingByte = 0xcc;

// The most entries of a jump table that are followed.
constexpr unsigned kMaxJumpTableEntries = 4096;

// Decoding up to the end of the code range.
constexpr std::uint64_t kToTheEnd = ~std::uint64_t{0};

const AddressField *branch_field(const std::vector<AddressField> &fields) {
	for (const AddressField &field : fields) {
		if (field.kind == AddressField::Kind::Branch) {
			return &field;
		}
	}
	return nullptr;
}

bool is_caller_saved(ZydisRegister reg) {
	return reg == ZYDIS_REGISTER_EAX || reg == ZYDIS_REGISTER_ECX || reg == ZYDIS_REGISTER_EDX;
}

// Which registers and stack slots of a 32-bit function built with -fPIC
// hold the address of the GOT, which such code reaches its data from. The
// instructions are followed in address order, not along jumps.
class GotTracker {
public:
	explicit GotTracker(std::uint64_t got) : got_(got) {}

	bool holds_got(ZydisRegister reg) const { return registers_.count(reg) != 0; }

	void step(const Decoded &decoded, std::uint64_t address) {
		const auto &instruction = decoded.instruction;
		const auto &first = decoded.operands[0];
		const auto &second = decoded.operands[1];
		const bool has_two = instruction.operand_count_visible == 2;
		// The pc thunk returned the address of this "add": the sum is the GOT.
		if (instruction.mnemonic == ZYDIS_MNEMONIC_ADD && has_two && first.type == ZYDIS_OPERAND_TYPE_REGISTER &&
		    second.type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
		    static_cast<std::uint32_t>(address + second.imm.value.u) == got_) {
			registers_.insert(first.reg.value);
			return;
		}
		if (instruction.mnemonic == ZYDIS_MNEMONIC_MOV && has_two) {
			if (first.type == ZYDIS_OPERAND_TYPE_REGISTER && second.type == ZYDIS_OPERAND_TYPE_REGISTER) {
				set(first.reg.value, holds_got(second.reg.value));
				return;
			}
			if (is_frame_slot(first) && second.type == ZYDIS_OPERAND_TYPE_REGISTER) {
				if (holds_got(second.reg.value)) {
					slots_.insert(first.mem.disp.value);
				} else {
					slots_.erase(first.mem.disp.value);
				}
				return;
			}
			if (first.type == ZYDIS_OPERAND_TYPE_REGISTER && is_frame_slot(second)) {
				set(first.reg.value, slots_.count(second.mem.disp.value) != 0);
				return;
			}
		}
		for (unsigned i = 0; i < instruction.operand_count; ++i) {
			const auto &operand = decoded.operands[i];
			if (operand.type == ZYDIS_OPERAND_TYPE_REGISTER && (operand.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE) != 0) {
				registers_.erase(ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LEGACY_32, operand.reg.value));
			}
		}
		if (instruction.meta.category == ZYDIS_CATEGORY_CALL) {
			for (auto it = registers_.begin(); it != registers_.end();) {
				it = is_caller_saved(*it) ? registers_.erase(it) : std::next(it);
			}
		}
	}

private:
	std::uint64_t got_;
	std::set<ZydisRegister> registers_;
	std::set<std::int64_t> slots_; // displacements from ebp

	static bool is_frame_slot(const ZydisDecodedOperand &operand) {
		return operand.type == ZYDIS_OPERAND_TYPE_MEMORY && operand.mem.base == ZYDIS_REGISTER_EBP &&
		       operand.mem.index == ZYDIS_REGISTER_NONE;
	}

	void set(ZydisRegister reg, bool holds) {
		if (holds) {
			registers_.insert(reg);
		} else {
			registers_.erase(reg);
		}
	}
};

} // namespace

class ProgramBuilder {
public:
	ProgramBuilder(Program &program, const Binary &binary)
	    : program_(program), binary_(binary), code_(binary) {}

	void build() {
		for (const auto &range : binary_.ranges()) {
			if (range.executable) {
				program_.code_.push_back({range.address, std::vector<std::uint8_t>(range.size, 0)});
			}
		}
		if (binary_.is_windows()) {
			find_windows_functions();
		} else {
			find_linux_functions();
		}
		collect_references();
	}

private:
	Program &program_;
	const Binary &binary_;
	Code code_;
	std::set<std::uint64_t> starts_; // of Windows functions

	std::uint8_t *flags_at(std::uint64_t address) {
		for (auto &code : program_.code_) {
			if (address >= code.address && address - code.address < code.flags.size()) {
				return &code.flags[address - code.address];
			}
		}
		return nullptr;
	}

	// Marks the instruction; false when it runs into bytes already covered.
	bool mark_instruction(std::uint64_t address, unsigned length) {
		std::uint8_t *flags = flags_at(address);
		if (flags == nullptr || flags_at(address + length - 1) == nullptr) {
			return false;
		}
		for (unsigned i = 0; i < length; ++i) {
			if ((flags[i] & kCovered) != 0) {
				return false;
			}
		}
		flags[0] |= kInstructionStart;
		for (unsigned i = 0; i < length; ++i) {
			flags[i] |= kCovered;
		}
		return true;
	}

	// Linux: the function symbols, each decoded from its start to its size.
	void find_linux_functions() {
		std::map<std::uint64_t, Function> by_address;
		for (const auto &[name, symbol] : binary_.elf()->symbols()) {
			if (!symbol.is_function || symbol.size == 0 || !binary_.is_executable(symbol.address)) {
				continue;
			}
			// A size that runs past the code is cut where the code ends.
			const MappedRange &code = *binary_.range_at(symbol.address);
			const std::uint64_t end = std::min(symbol.address + symbol.size, code.address + code.size);
			auto [found, is_new] = by_address.try_emplace(symbol.address, Function{symbol.address, end, name});
			if (!is_new) {
				found->second.end = std::max(found->second.end, end);
				found->second.name = std::min(found->second.name, name);
			}
		}
		for (auto &[address, function] : by_address) {
			for (std::uint64_t at = address; at < function.end;) {
				const auto instruction = code_.decode(at, kToTheEnd);
				if (!instruction || !mark_instruction(at, instruction->length())) {
					break;
				}
				at += instruction->length();
			}
			program_.functions_.push_back(std::move(function));
		}
	}

	// Whether the address lies inside a function of the 64-bit function
	// table, past its start: nothing starts there, whatever points to it.
	bool is_inside_runtime_function(std::uint64_t address) const {
		if (!binary_.is_windows()) {
			return false;
		}
		const auto &entries = binary_.pe()->runtime_functions();
		auto after = std::upper_bound(entries.begin(), entries.end(), address,
		                              [](std::uint64_t at, const RuntimeFunction &entry) { return at < entry.begin; });
		if (after == entries.begin()) {
			return false;
		}
		const RuntimeFunction &entry = *std::prev(after);
		return address < entry.end && address != entry.parent;
	}

	void add_start(std::uint64_t address, std::vector<std::uint64_t> &worklist) {
		if (binary_.is_executable(address) && !is_inside_runtime_function(address) &&
		    starts_.insert(address).second) {
			worklist.push_back(address);
		}
	}

	// The targets of a 32-bit jump table, "jmp [index*4 + table]": the
	// relocated pointers to code from the table's start on.
	std::vector<std::uint64_t> jump_table_targets(const InstructionAt &instruction) const {
		const Decoded &decoded = instruction.decoded;
		const std::uint64_t address = instruction.address;
		std::vector<std::uint64_t> targets;
		const ZydisDecodedOperand &operand = decoded.operands[0];
		const bool is_table_jump = !binary_.is_64bit() && operand.type == ZYDIS_OPERAND_TYPE_MEMORY &&
		                           operand.mem.index != ZYDIS_REGISTER_NONE && operand.mem.scale == 4 &&
		                           decoded.instruction.raw.disp.size == 32 &&
		                           binary_.is_relocated(address + decoded.instruction.raw.disp.offset);
		if (!is_table_jump) {
			return targets;
		}
		const std::uint64_t table = static_cast<std::uint32_t>(decoded.instruction.raw.disp.value);
		for (unsigned i = 0; i < kMaxJumpTableEntries; ++i) {
			const std::uint64_t entry = table + std::uint64_t{i} * 4;
			const auto target = binary_.read_number(entry, 4);
			if (!binary_.is_relocated(entry) || !target || !binary_.is_executable(*target)) {
				break;
			}
			targets.push_back(*target);
		}
		return targets;
	}

	// Follows the code of one function from its start: every instruction it
	// can reach gets marked, every call target becomes a function start.
	void explore(std::uint64_t start, std::vector<std::uint64_t> &worklist) {
		std::vector<std::uint64_t> blocks{start};
		while (!blocks.empty()) {
			std::uint64_t at = blocks.back();
			blocks.pop_back();
			for (;;) {
				const auto instruction = code_.decode(at, kToTheEnd);
				if (!instruction || !mark_instruction(at, instruction->length())) {
					break;
				}
				const Flow flow = code_.flow(*instruction);
				const std::vector<AddressField> fields = code_.address_fields(*instruction);
				const AddressField *branch = branch_field(fields);
				const std::optional<std::uint64_t> target = branch != nullptr ? branch->target : std::nullopt;
				// The address of a function, taken to store or pass it: an
				// immediate the loader relocates that points into code.
				for (const AddressField &field : fields) {
					if (field.kind == AddressField::Kind::Absolute && field.is_immediate && field.target) {
						add_start(*field.target, worklist);
					}
				}
				if (flow == Flow::Call && target) {
					add_start(*target, worklist);
				} else if (flow == Flow::ConditionalJump && target) {
					blocks.push_back(*target);
				} else if (flow == Flow::Jump) {
					if (target && starts_.count(*target) == 0) {
						blocks.push_back(*target);
					}
					for (const std::uint64_t entry : jump_table_targets(*instruction)) {
						blocks.push_back(entry);
					}
				}
				if (flow == Flow::Jump || flow == Flow::Stop) {
					break;
				}
				at += instruction->length();
			}
		}
	}

	void explore_all(std::vector<std::uint64_t> &worklist) {
		while (!worklist.empty()) {
			const std::uint64_t start = worklist.back();
			worklist.pop_back();
			explore(start, worklist);
		}
	}

	// Functions nothing refers to directly still follow the padding of the
	// function before them: an aligned address after int3 bytes starts one
	// when it is an instruction already, or is not covered by one.
	bool add_starts_after_padding(std::vector<std::uint64_t> &worklist) {
		const std::size_t before = starts_.size();
		for (const auto &code : program_.code_) {
			const std::uint8_t *data = binary_.data_at(code.address, code.flags.size());
			// The first aligned address past the range's start: the byte before
			// it is looked at.
			const std::uint64_t first = (code.address / kFunctionAlignment + 1) * kFunctionAlignment;
			for (std::uint64_t at = first; at - code.address < code.flags.size(); at += kFunctionAlignment) {
				const std::size_t offset = static_cast<std::size_t>(at - code.address);
				const bool follows_padding = data[offset - 1] == kPaddingByte && data[offset] != kPaddingByte;
				const bool is_free = (code.flags[offset] & kCovered) == 0 || (code.flags[offset] & kInstructionStart) != 0;
				// A function that ends on the boundary has no padding after it:
				// what follows its last instruction, when nothing covers it and
				// it is no jump table (relocated pointers), starts the next.
				const bool follows_code = (code.flags[offset - 1] & kCovered) != 0 &&
				                          (code.flags[offset] & kCovered) == 0 && data[offset] != kPaddingByte &&
				                          !binary_.is_relocated(at);
				if ((follows_padding && is_free) || follows_code) {
					add_start(at, worklist);
				}
			}
		}
		return starts_.size() != before;
	}

	// The parts of 64-bit functions that jump tables lead to are reached by
	// no jump this reader follows: what is left uncovered between the begin
	// and end of a function table entry is decoded in address order.
	void cover_runtime_functions() {
		for (const auto &entry : binary_.pe()->runtime_functions()) {
			for (std::uint64_t at = entry.begin; at < entry.end;) {
				const std::uint8_t *flags = flags_at(at);
				if (flags == nullptr) {
					break;
				}
				if ((*flags & kCovered) != 0) {
					++at;
					continue;
				}
				const auto instruction = code_.decode(at, entry.end);
				if (!instruction || !mark_instruction(at, instruction->length())) {
					++at;
					continue;
				}
				at += instruction->length();
			}
		}
	}

	void find_windows_functions() {
		const PeImage &pe = *binary_.pe();
		std::vector<std::uint64_t> worklist;
		for (const std::uint64_t address : pe.exports()) {
			add_start(address, worklist);
		}
		for (const auto &entry : pe.runtime_functions()) {
			// The parts of a function follow each other: only the first starts it.
			if (entry.parent == entry.begin) {
				add_start(entry.begin, worklist);
			}
		}
		// Pointers to code in data: vtables, callbacks, handlers.
		for (const std::uint64_t site : pe.relocation_sites()) {
			if (binary_.is_executable(site)) {
				continue;
			}
			if (const auto target = binary_.read_number(site, binary_.pointer_size())) {
				add_start(*target, worklist);
			}
		}
		do {
			explore_all(worklist);
		} while (add_starts_after_padding(worklist));
		cover_runtime_functions();

		for (auto start = starts_.begin(); start != starts_.end(); ++start) {
			const auto next = std::next(start);
			const MappedRange *range = binary_.range_at(*start);
			const std::uint64_t limit =
			    next != starts_.end() && range->contains(*next) ? *next : range->address + range->size;
			std::uint64_t end = *start;
			const std::uint8_t *flags = flags_at(*start);
			for (std::uint64_t at = *start; at < limit; ++at) {
				if ((flags[at - *start] & kCovered) != 0) {
					end = at + 1;
				}
			}
			if (end != *start) {
				program_.functions_.push_back({*start, end, {}});
			}
		}
	}

	// A target counts when the file has its bytes or a name for it
	// (variables without initial values have no bytes).
	void add_reference(std::uint32_t function, std::uint64_t from, std::uint64_t target, Reference::Kind kind) {
		if (binary_.range_at(target) != nullptr || !binary_.names_at(target).empty()) {
			program_.references_.push_back({from, target, kind, function});
		}
	}

	// The data an instruction names: by a field that holds an address (a
	// displacement relative to the instruction, an address the loader
	// relocates) or relative to the GOT (Linux 32-bit).
	void add_data_references(std::uint32_t function, const InstructionAt &instruction,
	                         const std::vector<AddressField> &fields, const GotTracker *got,
	                         std::uint64_t got_address) {
		const std::uint64_t address = instruction.address;
		const Decoded &decoded = instruction.decoded;
		for (unsigned i = 0; got != nullptr && i < decoded.instruction.operand_count_visible; ++i) {
			const auto &operand = decoded.operands[i];
			const bool is_got_relative = operand.type == ZYDIS_OPERAND_TYPE_MEMORY &&
			                             operand.mem.base != ZYDIS_REGISTER_NONE &&
			                             operand.mem.index == ZYDIS_REGISTER_NONE &&
			                             decoded.instruction.raw.disp.size == 32;
			if (!is_got_relative) {
				continue;
			}
			const std::uint64_t target = static_cast<std::uint32_t>(got_address + operand.mem.disp.value);
			const MappedRange *range = binary_.range_at(target);
			// Read-only data lies so far from the GOT that no member of an
			// object has that displacement; writable data lies next to it.
			const bool is_far = range != nullptr && !range->writable;
			if (is_far || got->holds_got(operand.mem.base)) {
				add_reference(function, address, target, Reference::Kind::Data);
			}
		}
		for (const AddressField &field : fields) {
			if (field.kind != AddressField::Kind::Branch && field.target) {
				add_reference(function, address, *field.target, Reference::Kind::Data);
			}
		}
	}

	void add_branch_reference(std::uint32_t index, const Function &function, std::uint64_t at, Flow flow,
	                          std::optional<std::uint64_t> target) {
		if (!target) {
			return;
		}
		if (flow == Flow::Call) {
			add_reference(index, at, *target, Reference::Kind::Call);
			return;
		}
		const bool leaves = *target < function.address || *target >= function.end;
		if (leaves && program_.function_at(*target) != nullptr) {
			add_reference(index, at, *target, Reference::Kind::Jump);
		}
	}

	void collect_references() {
		std::uint64_t got_address = 0;
		bool has_got = false;
		if (!binary_.is_windows() && !binary_.is_64bit()) {
			const std::vector<Symbol> got = binary_.symbols_named("_GLOBAL_OFFSET_TABLE_");
			if (got.size() == 1) {
				got_address = got.front().address;
				has_got = true;
			}
		}
		for (std::uint32_t index = 0; index < program_.functions_.size(); ++index) {
			const Function &function = program_.functions_[index];
			const std::uint32_t first_reference = static_cast<std::uint32_t>(program_.references_.size());
			GotTracker got(got_address);
			const std::uint8_t *flags = flags_at(function.address);
			for (std::uint64_t at = function.address; at < function.end; ++at) {
				if ((flags[at - function.address] & kInstructionStart) == 0) {
					continue;
				}
				const auto instruction = code_.decode(at, kToTheEnd);
				if (!instruction) {
					continue;
				}
				const Flow flow = code_.flow(*instruction);
				const std::vector<AddressField> fields = code_.address_fields(*instruction);
				const AddressField *branch = branch_field(fields);
				const bool is_branch = flow == Flow::Call || flow == Flow::Jump || flow == Flow::ConditionalJump;
				if (branch != nullptr && is_branch) {
					// A call of an imported function that a relocation names
					// leads nowhere in the binary.
					add_branch_reference(index, function, at, flow, branch->target);
				} else {
					add_data_references(index, *instruction, fields, has_got ? &got : nullptr, got_address);
				}
				if (has_got) {
					got.step(instruction->decoded, at);
				}
			}
			program_.reference_spans_.push_back(
			    {first_reference, static_cast<std::uint32_t>(program_.references_.size())});
		}
		program_.by_target_.resize(program_.references_.size());
		for (std::uint32_t i = 0; i < program_.by_target_.size(); ++i) {
			program_.by_target_[i] = i;
		}
		const auto &references = program_.references_;
		std::sort(program_.by_target_.begin(), program_.by_target_.end(), [&](std::uint32_t a, std::uint32_t b) {
			return references[a].target != references[b].target ? references[a].target < references[b].target : a < b;
		});
	}
};

Program Program::analyze(const Binary &binary) {
	Program program(binary);
	ProgramBuilder(program, binary).build();
	return program;
}

const Function *Program::function_at(std::uint64_t address) const {
	const auto found = std::lower_bound(functions_.begin(), functions_.end(), address,
	                                    [](const Function &function, std::uint64_t at) { return function.address < at; });
	return found != functions_.end() && found->address == address ? &*found : nullptr;
}

const Function *Program::function_containing(std::uint64_t address) const {
	auto after = std::upper_bound(functions_.begin(), functions_.end(), address,
	                              [](std::uint64_t at, const Function &function) { return at < function.address; });
	if (after == functions_.begin()) {
		return nullptr;
	}
	const Function &function = *std::prev(after);
	return address < function.end ? &function : nullptr;
}

std::vector<const Function *> Program::functions_named(const std::string &symbol) const {
	std::vector<const Function *> found;
	for (const Symbol &named : binary_->symbols_named(symbol)) {
		if (const Function *function = function_at(named.address)) {
			found.push_back(function);
		}
	}
	return found;
}

const Function &Program::function_named(const std::string &symbol) const {
	const std::vector<const Function *> found = functions_named(symbol);
	if (found.empty()) {
		throw ProgramError(std::string("the ") + (binary_->is_windows() ? "Windows" : "Linux") +
		                   " binary has no function " + symbol);
	}
	if (found.size() > 1) {
		throw ProgramError("symbol " + symbol + " is defined at several addresses");
	}
	return *found.front();
}

const Function &Program::function_of(const Reference &reference) const {
	const bool is_ours = !references_.empty() && &reference >= references_.data() &&
	                     &reference < references_.data() + references_.size();
	if (!is_ours) {
		char from[32];
		std::snprintf(from, sizeof(from), "0x%" PRIx64, reference.from);
		throw ProgramError(std::string("the reference from ") + from + " is not of this program");
	}
	return functions_[reference.function];
}

std::uint32_t Program::index_of(const Function &function) const {
	const bool is_ours = !functions_.empty() && &function >= functions_.data() &&
	                     &function < functions_.data() + functions_.size();
	if (!is_ours) {
		throw ProgramError("the function " + label_of(function) + " is not of this program");
	}
	return static_cast<std::uint32_t>(&function - functions_.data());
}

std::pair<const Reference *, const Reference *> Program::references_from(const Function &function) const {
	const auto [first, last] = reference_spans_[index_of(function)];
	return {references_.data() + first, references_.data() + last};
}

std::vector<const Reference *> Program::references_to(std::uint64_t address) const {
	std::vector<const Reference *> found;
	auto at = std::lower_bound(by_target_.begin(), by_target_.end(), address,
	                           [&](std::uint32_t index, std::uint64_t target) { return references_[index].target < target; });
	for (; at != by_target_.end() && references_[*at].target == address; ++at) {
		found.push_back(&references_[*at]);
	}
	return found;
}

std::vector<std::uint64_t> Program::instructions_of(const Function &function) const {
	std::vector<std::uint64_t> addresses;
	for (const auto &code : code_) {
		if (function.address < code.address || function.address - code.address >= code.flags.size()) {
			continue;
		}
		for (std::uint64_t at = function.address; at < function.end; ++at) {
			if ((code.flags[at - code.address] & kInstructionStart) != 0) {
				addresses.push_back(at);
			}
		}
	}
	return addresses;
}

std::string Program::label_of(const Function &function) const {
	if (!function.name.empty()) {
		return function.name;
	}
	char label[32];
	std::snprintf(label, sizeof(label), "sub_%" PRIx64, function.address);
	return label;
}

} // namespace gamedata_recipes
