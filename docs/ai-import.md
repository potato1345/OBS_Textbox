# AI import

*Import › AI import* reads a PDF or DOCX file, sends the text to an AI model and turns the answer into cards. Check the preview before applying.

- The instructions come from your **master prompt file** (*Settings › Import*). Without one, a neutral default is used. Example: [`plugin/data/examples/master-prompt-example.md`](../plugin/data/examples/master-prompt-example.md).
- The plugin always adds the output format and the **row names of your cards**, so a prompt can fill each row by name.
- Without an API key, or if the provider fails, an **offline analysis** guesses entries from line patterns. The preview says so.

## Providers

Choose the provider in *Settings › Import › AI provider*. Each provider keeps its own base URL, key file and model.

| Provider | Default address | Key | Default model |
|---|---|---|---|
| OpenRouter (default) | `https://openrouter.ai/api/v1` | `OPENROUTER_API_KEY` | `deepseek/deepseek-v4.1-flash-1017` |
| Anthropic | `https://api.anthropic.com/v1` | `ANTHROPIC_API_KEY` | `claude-haiku-5-5` |
| Google Gemini | OpenAI-compatible Gemini endpoint | `GEMINI_API_KEY` / `GOOGLE_API_KEY` | `gemini-3.5-flash-lite` |
| Ollama (local) | `http://127.0.0.1:11434/v1` | none | first loaded model |
| Strata (local) | `http://127.0.0.1:8080/v1` | optional | the loaded model |
| OpenAI-compatible | `http://localhost:1234/v1` (LM Studio) | optional | first model of the server |

- **Load models** asks the provider for its model list (OpenRouter shows prices). **Test connection** sends a very short request.
- **Automatic (free models)** picks a free OpenRouter model for each import.
- Errors name the cause: no key, local server not running, invalid key (HTTP 401), model or address not found (HTTP 404), rate limit (HTTP 429).

## API keys

Per provider, choose an **API key file**, e.g. `api.env` with the line `OPENROUTER_API_KEY=sk-or-…` (a file with just the key works too). Without a file, the provider's environment variable is used. `OPENAI_API_KEY` is only sent to `api.openai.com`.

The key is never stored in the plugin state, never logged and never shown in the settings.

## Local models

- **Ollama**: install it and pull a model (`ollama pull llama3.2`).
- **Strata**: start the app or `strata launch`.
- **LM Studio**: start the server in the Developer tab and choose *OpenAI-compatible*. llama.cpp (`llama-server`) and vLLM work the same way.

Local models can take several minutes per document.

## MarkItDown

PDF and DOCX need **Python 3.10+** with `markitdown`:

```bash
python -m pip install markitdown
```

The plugin looks for `py.exe`, `C:\Program Files\Python3xx\`, `%LOCALAPPDATA%\Programs\Python\` and `PATH`. Set the path by hand in *Settings › Import › MarkItDown Python path* if needed.
