namespace Assistant.Contracts
{
    /// <summary>Same values as toolport::InvokeStatus on the C++ side.</summary>
    public enum ToolCallStatus
    {
        Ok = 0,
        InvalidArguments = 1,
        ToolError = 2,
        UnknownTool = 3,
        InternalError = 4,
    }

    /// <summary>Result of <see cref="IToolPort.Invoke"/>.</summary>
    public sealed class ToolCallResult
    {
        public ToolCallResult(ToolCallStatus status, string json)
        {
            Status = status;
            Json = json ?? "{}";
        }

        public ToolCallStatus Status { get; }

        /// <summary>The tool output on success, otherwise {"error": "..."}.</summary>
        public string Json { get; }

        public bool IsSuccess => Status == ToolCallStatus.Ok;
    }
}
