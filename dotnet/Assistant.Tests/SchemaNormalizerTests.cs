using System;
using System.Text.Json.Nodes;
using Assistant.Mcp;
using Xunit;

namespace Assistant.Tests
{
    public class SchemaNormalizerTests
    {
        [Fact]
        public void Lifts_root_definition_so_type_object_is_at_the_root()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppFlatSchema);

            Assert.Equal("object", (string)schema["type"]);
            Assert.Equal("string", (string)schema["properties"]["id"]["type"]);
            Assert.False((bool)schema["additionalProperties"]);
            Assert.Null(schema["$ref"]);
            Assert.Null(schema["$schema"]);
        }

        [Fact]
        public void Drops_definitions_when_nothing_references_them()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppFlatSchema);

            Assert.Null(schema["$defs"]);
        }

        [Fact]
        public void Keeps_definitions_for_nested_types()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppInputSchema);

            Assert.Equal("object", (string)schema["type"]);
            Assert.Equal("#/$defs/app__Item", (string)schema["properties"]["items"]["items"]["$ref"]);
            Assert.NotNull(schema["$defs"]["app__Item"]);
        }

        [Fact]
        public void Supports_legacy_definitions_key()
        {
            const string legacy =
                "{\"$ref\":\"#/definitions/A\",\"definitions\":{\"A\":{\"type\":\"object\",\"properties\":{\"b\":{\"$ref\":\"#/definitions/B\"}}}," +
                "\"B\":{\"type\":\"string\"}}}";

            JsonObject schema = SchemaNormalizer.Normalize(legacy);

            Assert.Equal("object", (string)schema["type"]);
            Assert.NotNull(schema["definitions"]["B"]);
        }

        [Fact]
        public void Leaves_hand_written_schemas_unchanged()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.HandWrittenSchema);

            Assert.Equal(Descriptors.HandWrittenSchema, schema.ToJsonString());
        }

        [Fact]
        public void Rejects_non_object_schemas_and_missing_definitions()
        {
            Assert.Throws<ArgumentException>(() => SchemaNormalizer.Normalize("[1,2]"));
            Assert.Throws<ArgumentException>(() => SchemaNormalizer.Normalize(""));
            Assert.Throws<InvalidOperationException>(() => SchemaNormalizer.Normalize("{\"$ref\":\"#/$defs/Missing\",\"$defs\":{}}"));
        }
    }
}
