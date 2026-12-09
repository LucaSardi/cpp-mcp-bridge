using System;

namespace Assistant.Contracts
{
    /// <summary>Same values as toolport::InvokeStatus on the C++ side.</summary>
    public enum ToolCallStatus
    {
        Ok = 0,
        InvalidArguments = 1,
        ToolFailed = 2,
        UnknownTool = 3,
        InternalError = 4,
    }

    /// <summary>Error codes set by the native port itself (toolport::error_codes). Tools may use their own codes.</summary>
    public static class ToolErrorCodes
    {
        public const string InvalidArguments = "invalid_arguments";
        public const string UnknownTool = "unknown_tool";
        public const string InternalError = "internal_error";
        public const string ToolFailed = "tool_failed";
    }

    /// <summary>Result of <see cref="IToolPort.Invoke"/>: the output on success, otherwise message and code.</summary>
    public sealed class ToolCallResult
    {
        private ToolCallResult(ToolCallStatus status, string json, string errorMessage, string errorCode)
        {
            Status = status;
            Json = json;
            ErrorMessage = errorMessage;
            ErrorCode = errorCode;
        }

        public static ToolCallResult Success(string json)
        {
            if (json == null) throw new ArgumentNullException(nameof(json));
            return new ToolCallResult(ToolCallStatus.Ok, json, null, null);
        }

        public static ToolCallResult Failure(ToolCallStatus status, string errorMessage, string errorCode)
        {
            if (status == ToolCallStatus.Ok) throw new ArgumentException("A failure needs a failure status.", nameof(status));
            if (string.IsNullOrEmpty(errorMessage)) throw new ArgumentException("A failure needs a message.", nameof(errorMessage));
            if (string.IsNullOrEmpty(errorCode)) throw new ArgumentException("A failure needs a code.", nameof(errorCode));
            return new ToolCallResult(status, null, errorMessage, errorCode);
        }

        public ToolCallStatus Status { get; }

        public bool IsSuccess => Status == ToolCallStatus.Ok;

        /// <summary>The tool output as JSON; null on failure.</summary>
        public string Json { get; }

        /// <summary>What the model reads; null on success.</summary>
        public string ErrorMessage { get; }

        /// <summary>Machine-readable code, e.g. "not_found" or one of <see cref="ToolErrorCodes"/>; null on success.</summary>
        public string ErrorCode { get; }
    }
}
