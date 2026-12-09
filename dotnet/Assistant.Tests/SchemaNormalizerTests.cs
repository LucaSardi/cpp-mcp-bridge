using System;
using System.Text.Json.Nodes;
using Assistant.Mcp;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class SchemaNormalizerTests
    {
        [Test]
        public void Lifts_root_definition_so_type_object_is_at_the_root()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppFlatSchema);

            Assert.That((string)schema["type"], Is.EqualTo("object"));
            Assert.That((string)schema["properties"]["id"]["type"], Is.EqualTo("string"));
            Assert.That((bool)schema["additionalProperties"], Is.False);
            Assert.That(schema["$ref"], Is.Null);
            Assert.That(schema["$schema"], Is.Null);
        }

        [Test]
        public void Drops_definitions_when_nothing_references_them()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppFlatSchema);

            Assert.That(schema["$defs"], Is.Null);
        }

        [Test]
        public void Keeps_definitions_for_nested_types()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.ReflectCppInputSchema);

            Assert.That((string)schema["type"], Is.EqualTo("object"));
            Assert.That((string)schema["properties"]["items"]["items"]["$ref"], Is.EqualTo("#/$defs/app__Item"));
            Assert.That(schema["$defs"]["app__Item"], Is.Not.Null);
        }

        [Test]
        public void Supports_legacy_definitions_key()
        {
            const string legacy =
                "{\"$ref\":\"#/definitions/A\",\"definitions\":{\"A\":{\"type\":\"object\",\"properties\":{\"b\":{\"$ref\":\"#/definitions/B\"}}}," +
                "\"B\":{\"type\":\"string\"}}}";

            JsonObject schema = SchemaNormalizer.Normalize(legacy);

            Assert.That((string)schema["type"], Is.EqualTo("object"));
            Assert.That(schema["definitions"]["B"], Is.Not.Null);
        }

        [Test]
        public void Leaves_hand_written_schemas_unchanged()
        {
            JsonObject schema = SchemaNormalizer.Normalize(Descriptors.HandWrittenSchema);

            Assert.That(schema.ToJsonString(), Is.EqualTo(Descriptors.HandWrittenSchema));
        }

        [Test]
        public void Rejects_non_object_schemas_and_missing_definitions()
        {
            Assert.Throws<ArgumentException>((Action)(() => SchemaNormalizer.Normalize("[1,2]")));
            Assert.Throws<ArgumentException>((Action)(() => SchemaNormalizer.Normalize("")));
            Assert.Throws<InvalidOperationException>((Action)(() => SchemaNormalizer.Normalize("{\"$ref\":\"#/$defs/Missing\",\"$defs\":{}}")));
        }
    }
}
