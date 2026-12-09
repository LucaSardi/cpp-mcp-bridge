using System.Text.Json.Nodes;
using Assistant.Contracts;
using Assistant.Mcp;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class McpToolDefinitionTests
    {
        [Test]
        public void Maps_all_metadata_to_the_MCP_tool_shape()
        {
            var descriptor = new ToolDescriptor(
                "delete_wall",
                "Delete wall",
                "Deletes a wall.",
                new ToolAnnotationsInfo("Delete wall (annotation)", false, true, true, false),
                Descriptors.ReflectCppFlatSchema,
                Descriptors.ReflectCppFlatSchema);

            JsonObject tool = McpToolDefinition.FromDescriptor(descriptor);

            Assert.That((string)tool["name"], Is.EqualTo("delete_wall"));
            Assert.That((string)tool["title"], Is.EqualTo("Delete wall"));
            Assert.That((string)tool["description"], Is.EqualTo("Deletes a wall."));
            Assert.That((string)tool["inputSchema"]["type"], Is.EqualTo("object"));
            Assert.That((string)tool["outputSchema"]["type"], Is.EqualTo("object"));

            var annotations = (JsonObject)tool["annotations"];
            Assert.That((string)annotations["title"], Is.EqualTo("Delete wall (annotation)"));
            Assert.That((bool)annotations["readOnlyHint"], Is.False);
            Assert.That((bool)annotations["destructiveHint"], Is.True);
            Assert.That((bool)annotations["idempotentHint"], Is.True);
            Assert.That((bool)annotations["openWorldHint"], Is.False);
        }

        [Test]
        public void Omits_everything_that_is_not_set()
        {
            JsonObject tool = McpToolDefinition.FromDescriptor(Descriptors.Simple("plain"));

            Assert.That(tool["title"], Is.Null);
            Assert.That(tool["outputSchema"], Is.Null);
            Assert.That(tool["annotations"], Is.Null);
        }

        [Test]
        public void Only_set_annotation_hints_are_sent()
        {
            var descriptor = new ToolDescriptor("t", null, "d", new ToolAnnotationsInfo(null, true, null, null, null),
                Descriptors.ReflectCppFlatSchema, null);

            var annotations = (JsonObject)McpToolDefinition.FromDescriptor(descriptor)["annotations"];

            Assert.That(annotations, Has.Count.EqualTo(1));
            Assert.That((bool)annotations["readOnlyHint"], Is.True);
        }
    }
}
