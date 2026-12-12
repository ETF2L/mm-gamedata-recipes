// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/listing.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "formatter.hpp"

namespace gamedata_recipes {

namespace {

// The name an address goes by in the instruction text; "" for none.
std::string name_in_text(const Program &program, const ListingNames &names, std::uint64_t address) {
	const Binary &binary = program.binary();
	const std::string symbols = joined_names(binary.names_at(address));
	if (!symbols.empty()) {
		return symbols;
	}
	// A Windows instruction holds the address of a text; a Linux one built
	// with -fPIC does not, so there the text stays in the note.
	if (binary.is_windows()) {
		if (const auto text = binary.string_at(address)) {
			return quoted_text(*text, kListedTextLength);
		}
	}
	std::string name = names.name(address);
	if (!name.empty()) {
		return name;
	}
	const Function *function = program.function_at(address);
	return function != nullptr ? program.label_of(*function) : std::string();
}

// What is at the target of a data reference, in words; "" for nothing
// worth a note.
std::string describe_target(const Program &program, std::uint64_t target, const std::string &text,
                            const AddressDescriber &describe) {
	const Binary &binary = program.binary();
	const auto mentioned = [&](const std::string &name) { return text.find(name) != std::string::npos; };
	if (const auto string = binary.string_at(target)) {
		const std::string quoted = quoted_text(*string, kListedTextLength);
		return mentioned(quoted) ? std::string() : quoted;
	}
	const auto names = binary.names_at(target);
	if (!names.empty()) {
		return mentioned(names.front()) ? std::string() : joined_names(names);
	}
	std::string description = describe(target);
	if (!description.empty()) {
		return description;
	}
	if (const Function *function = program.function_at(target)) {
		const std::string label = program.label_of(*function);
		return mentioned(label) ? std::string() : label;
	}
	// A pointer to something with a name: a slot of the GOT, for instance.
	const std::string imported = binary.imported_symbol_at(target);
	if (!imported.empty()) {
		return "-> " + imported;
	}
	if (binary.is_relocated(target)) {
		if (const auto pointee = binary.pointer_at(target)) {
			const auto pointee_names = binary.names_at(*pointee);
			if (!pointee_names.empty()) {
				return "-> " + joined_names(pointee_names);
			}
		}
	}
	return {};
}

} // namespace

std::vector<ListedInstruction> list_function(const Program &program, const Function &function,
                                             const ListingNames &names) {
	const Code code(program.binary());
	// The instruction being formatted and its fields that hold addresses.
	const InstructionAt *current = nullptr;
	std::vector<AddressField> fields;
	// A field that holds an address shows the symbol of the relocation that
	// fills it, else the name of where it leads. Other immediates are
	// numbers.
	const InstructionFormatter formatter([&](const AddressInText &text) -> std::string {
		const auto field = std::find_if(fields.begin(), fields.end(), [&](const AddressField &candidate) {
			return current->address + candidate.offset == text.field_address;
		});
		if (field == fields.end()) {
			return text.is_immediate ? std::string() : name_in_text(program, names, text.address);
		}
		if (!field->symbol.empty()) {
			return field->symbol;
		}
		return field->target ? name_in_text(program, names, *field->target) : std::string();
	});

	auto [reference, last_reference] = program.references_from(function);
	std::vector<ListedInstruction> listing;
	for (const InstructionAt &instruction_at : code.instructions_of(program, function)) {
		current = &instruction_at;
		fields = code.address_fields(instruction_at);
		const std::uint64_t address = instruction_at.address;
		std::optional<std::string> text = formatter.format(instruction_at.decoded, address);
		if (!text) {
			throw DisassemblyError("cannot format " + program.label_of(function) + " at offset " +
			                       std::to_string(address - function.address));
		}
		const std::uint8_t *bytes = instruction_at.bytes;
		ListedInstruction instruction{address, {bytes, bytes + instruction_at.length()}, std::move(*text), {},
		                              encoded_numbers(instruction_at.decoded, address)};
		for (; reference != last_reference && reference->from <= address; ++reference) {
			if (reference->from != address) {
				continue;
			}
			std::string note = reference->kind == Reference::Kind::Data
			                       ? describe_target(program, reference->target, instruction.text, names.describe)
			                       : names.describe(reference->target);
			if (!note.empty() && instruction.note.find(note) == std::string::npos) {
				instruction.note += (instruction.note.empty() ? "" : ", ") + note;
			}
		}
		listing.push_back(std::move(instruction));
	}
	return listing;
}

} // namespace gamedata_recipes
