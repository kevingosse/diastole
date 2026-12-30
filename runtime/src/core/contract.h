// The contract: which data, streams and commands the app offers its UI, and what their values look like.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "json.h"
#include "package.h"

namespace dia {

// One step of a data path: "tracks[3].liked" is the member "tracks", then 3, then "liked".
using PathStep = std::variant<std::string, size_t>;

// Splits a path. Names that aren't plain can be written as ["any text"]. The first step is always a name.
bool parse_path(std::string_view text, std::vector<PathStep>& out);
// The one way to write a path: two texts are equal exactly if they lead to the same place.
std::string path_to_text(const std::vector<PathStep>& path);
// How many of the first steps can be written without quotes. UIs don't know the quoted form.
size_t plain_steps(const std::vector<PathStep>& path);

struct Type {
  enum class Kind { kString, kNumber, kBoolean, kNull, kLiteral, kArray, kObject, kRecord, kUnion, kRef };
  struct Field;

  Kind kind = Kind::kNull;
  Json literal;               // kLiteral
  std::vector<Type> of;       // kArray and kRecord: one. kUnion: the alternatives.
  std::vector<Field> fields;  // kObject
  const Type* target = nullptr;  // kRef
};

struct Type::Field {
  std::string name;
  Type type;
  bool optional = false;
};

class Contract {
 public:
  struct Stream {
    std::string name;
    size_t length = 0;
    size_t offset = 0;  // all streams live in one block, one after the other
  };
  struct Command {
    std::string name;
    std::vector<Type::Field> params;
    std::optional<Type> returns;  // empty: nobody waits for an answer
  };

  // Null, with a reason, if the JSON isn't a contract.
  static std::shared_ptr<const Contract> parse(std::string_view json, std::string& error);

  const Json& json() const { return json_; }
  const std::string& hash() const { return hash_; }

  const std::vector<Type::Field>& data() const { return data_; }
  const std::vector<Stream>& streams() const { return streams_; }
  size_t stream_floats() const { return stream_floats_; }

  const Type* find_data(std::string_view name) const;
  const Stream* find_stream(std::string_view name) const;
  const Command* find_command(std::string_view name) const;

  // What a package uses but the app doesn't offer, as a sentence. Empty if everything is there.
  std::string missing_for(const Package& package) const;

  // Checks a value against a type. `what` names the value in the message: "id should be a string, not a number".
  bool check(const Type& type, const Json& value, const std::string& what, std::string& error) const;

  // The same for a value that goes to a place inside a data member.
  bool check_at(const std::vector<PathStep>& path, const Json& value, std::string& error) const;

  // Checks what a UI passes to a command, and leaves only what the contract names: the app never sees anything else.
  bool check_call(const Command& command, Json& args, std::string& error) const;

 private:
  Contract() = default;
  bool read_type(const Json& json, Type& out, int depth, std::string& error);
  bool read_fields(const Json& json, const Json* optional, std::vector<Type::Field>& out, int depth, std::string& error);

  Json json_;
  std::string hash_;
  std::map<std::string, Type, std::less<>> types_;
  std::vector<Type::Field> data_;
  std::vector<Stream> streams_;
  size_t stream_floats_ = 0;
  std::vector<Command> commands_;
};

}  // namespace dia
