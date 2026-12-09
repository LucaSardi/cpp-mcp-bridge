using System.Linq;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Assistant.Contracts;
using Assistant.Mcp;
using Assistant.Mcp.Mock;
using NUnit.Framework;

namespace Assistant.Tests
{
    public class RegistrationAndServerTests
    {
        private sealed class Setup
        {
            public readonly FakeToolPort Port = new FakeToolPort();
            public readonly MockToolCollection Tools = new MockToolCollection();
            public readonly MockMcpServer Server;

            public Setup()
            {
                Server = new MockMcpServer(Tools);
            }

            /// <summary>What the host does at startup: read the native tools once.</summary>
            public int Register()
            {
                return NativeToolRegistration.RegisterAll(Port, Tools, null);
            }

            public async Task<JsonObject> Request(string json)
            {
                return (JsonObject)JsonNode.Parse(await Server.HandleRequestAsync(json, CancellationToken.None));
            }

            public async Task<string[]> ListedNames()
            {
                var response = await Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}");
                return ((JsonArray)response["result"]["tools"]).Select(t => (string)t["name"]).ToArray();
            }
        }

        [Test]
        public async Task Registers_all_native_tools_sorted_by_name()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("b"), a => Descriptors.Ok("{}"));
            s.Port.Add(Descriptors.Simple("a"), a => Descriptors.Ok("{}"));

            Assert.That(s.Register(), Is.EqualTo(2));

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "a", "b" }));
        }

        [Test]
        public async Task A_tool_with_a_broken_schema_is_skipped_others_stay()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("good"), x => Descriptors.Ok("{}"));
            s.Port.Add(new ToolDescriptor("broken", null, "d", null, "{\"$ref\":\"#/$defs/Missing\",\"$defs\":{}}", null),
                x => Descriptors.Ok("{}"));

            Assert.That(s.Register(), Is.EqualTo(1));

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "good" }));
        }

        [Test]
        public async Task The_tool_set_is_read_once_later_native_tools_are_not_listed()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            s.Register();

            s.Port.Add(Descriptors.Simple("late"), x => Descriptors.Ok("{}"));

            Assert.That(await s.ListedNames(), Is.EqualTo(new[] { "a" }));
        }

        [Test]
        public async Task Tools_call_round_trip_and_protocol_errors()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("echo"), args => Descriptors.Ok(args));
            s.Register();

            var ok = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"id\":\"ä\"}}}");
            Assert.That((int)ok["id"], Is.EqualTo(7));
            Assert.That((string)ok["result"]["content"][0]["text"], Is.EqualTo("{\"id\":\"ä\"}"));

            var unknown = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"nope\"}}");
            Assert.That((int)unknown["error"]["code"], Is.EqualTo(-32602));

            var badArgs = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":[1]}}");
            Assert.That((int)badArgs["error"]["code"], Is.EqualTo(-32602));

            var noMethod = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"prompts/list\"}");
            Assert.That((int)noMethod["error"]["code"], Is.EqualTo(-32601));

            var notJson = await s.Request("not json");
            Assert.That((int)notJson["error"]["code"], Is.EqualTo(-32700));
        }

        [Test]
        public async Task An_exception_in_a_tool_becomes_isError_and_bad_requests_are_rejected()
        {
            var s = new Setup();
            s.Port.Add(Descriptors.Simple("throws"), args => { throw new System.InvalidOperationException("bridge down"); });
            s.Register();

            var result = (await s.Request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"throws\"}}"))["result"];
            Assert.That((bool)result["isError"], Is.True);
            Assert.That((string)result["content"][0]["text"], Does.Contain("bridge down"));

            var noMethod = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":42}");
            Assert.That((int)noMethod["error"]["code"], Is.EqualTo(-32600));

            var noName = await s.Request("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":5}}");
            Assert.That((int)noName["error"]["code"], Is.EqualTo(-32602));
        }

        [Test]
        public async Task Host_start_and_stop()
        {
            var port = new FakeToolPort();
            port.Add(Descriptors.Simple("a"), x => Descriptors.Ok("{}"));
            var host = new AssistantHost(port, null);

            host.Start();
            Assert.That(host.IsRunning, Is.True);
            var tools = await host.Client.ListToolsAsync();
            Assert.That(tools, Has.Count.EqualTo(1));

            host.Stop();
            Assert.That(host.IsRunning, Is.False);
        }
    }
}
