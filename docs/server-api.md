# Tune server API, version 1

ChipPlayer can list, search and play tunes from any server that follows this document. The user enters the server's address and, if it needs one, a token. `openapi.yaml` describes the same API for tools.

Everything is an HTTP `GET` that answers with JSON in UTF-8, except for the tune files themselves. The player never writes to a server; at most it says that a tune was played, if the server keeps statistics.

## Address

The user enters a base address such as `https://tunes.example.org` or `http://192.168.1.20:8080/chip`. Below it is written `{base}`, without a slash at the end. Without `http://` or `https://` in front, the player takes `https://`.

| Request | Answers with |
| --- | --- |
| `GET {base}/v1/info` | what the server is |
| `GET {base}/v1/browse?path=…` | one folder |
| `GET {base}/v1/search?q=…` | tunes that match, optional |
| `GET {base}/v1/stats?list=…` | what is played most, optional |
| `GET {base}/v1/random` | a tune of the server's choice, optional |
| `GET {base}/v1/played?file=…` | nothing: the player reports a play, optional |
| any address given in a tune's `files` | the file |

## Token

If the user has entered a token, every request to the server carries

```
Authorization: Bearer <token>
```

The player sends the token only to the scheme, host and port of the base address. A file on another host, or behind a redirect to one, is asked for without it.

## Who is asking

Every request names the player, its version and its system, for the server's statistics:

```
User-Agent: ChipPlayer/0.4.0 (Android)
```

The system is `Android`, `Linux`, `macOS` or `Windows`. Players inside a web page cannot change `User-Agent`. They send `X-ChipPlayer-Client: ChipPlayer/0.4.0 (Web)` or `(Samsung TV)` instead. A server for web pages on other hosts should name this header in `Access-Control-Allow-Headers`; if it does not, the player asks again without it. A server may ignore all this.

## `GET /v1/info`

The player asks for this first, to see that it talks to a tune server.

```json
{ "api": "chipplayer", "version": 1, "name": "My tunes", "search": true, "filters": ["title", "author"],
  "formats": [ { "name": "SID", "detail": "Commodore 64" }, { "name": "MOD", "detail": "Amiga" } ] }
```

| Field | Type | |
| --- | --- | --- |
| `api` | string, required | always `chipplayer` |
| `version` | number, required | always `1` |
| `name` | string | shown above the list |
| `search` | boolean | `true` when `/v1/search` exists. Without it the player shows no search field. |
| `filters` | array of strings | Where a search can look: any of `title` and `author`. The player shows a button for each, to turn on and off. Leave it out if the server does not know `in`. |
| `formats` | array | What a search can be limited to, for a list in which the user ticks one or more. Each has a `name`, without commas, and may have a `detail` to show beside it. Leave it out if the server does not know `format`. |
| `stats` | array of strings | The lists that `/v1/stats` has: any of `top`, `rising`, `composers` and `machines`. With one or more of them the player also reports plays. |
| `random` | boolean | `true` when `/v1/random` exists |

## `GET /v1/browse`

| Parameter | |
| --- | --- |
| `path` | The folder. Empty for the top. Otherwise a `path` that the server gave earlier; the player never makes one up. |
| `cursor` | Only when asking for more of the same folder: the `next` of the answer before |

```json
{
  "entries": [
    { "type": "folder", "name": "Hubbard, Rob", "path": "c64/hubbard" },
    {
      "type": "tune",
      "name": "Commando",
      "author": "Rob Hubbard",
      "format": "SID",
      "songs": 19,
      "lengths": [215, 68.5],
      "files": [ { "name": "Commando.sid", "url": "files/1001" } ]
    },
    {
      "type": "tune",
      "name": "Turrican 2: intro",
      "author": "Chris Hülsbeck",
      "format": "TFMX",
      "files": [
        { "name": "mdat.turrican 2", "url": "files/2001" },
        { "name": "smpl.turrican 2", "url": "files/2002" }
      ]
    }
  ],
  "next": "page-2"
}
```

| Field | Type | |
| --- | --- | --- |
| `entries` | array, required | shown in the order given |
| `next` | string | Present when there is more. The player sends it back as `cursor`. Leave it out, or use `null`, on the last page. |

### A folder

| Field | Type | |
| --- | --- | --- |
| `type` | string, required | `folder` |
| `name` | string, required | |
| `path` | string, required | anything that identifies it to the server; not empty |

### A tune

| Field | Type | |
| --- | --- | --- |
| `type` | string, required | `tune` |
| `name` | string | shown in the list; without it, `title` or the first file's name |
| `title` | string | |
| `author` | string | shown beside the name, and while playing if the file itself names nobody |
| `format` | string | shown beside the name when there is no author |
| `songs` | number | how many songs the file holds |
| `lengths` | array of numbers | Seconds for each song, the first song first. Use `0` where it is not known. SID tunes do not know when they end, so this is worth having. The player adds three seconds in which it fades out. |
| `files` | array, required | The first is the tune. The rest are files it needs, such as separate samples. |

Each file has:

| Field | Type | |
| --- | --- | --- |
| `name` | string, required | The original file name. **Amiga formats are recognised by it**, so keep names such as `mdat.title`, `title.mod` or `dw.title` as they are, also when the address looks different. |
| `url` | string, required | Absolute, or relative to `{base}/`. `files/1001` becomes `{base}/files/1001`, and `/files/1001` starts at the host's root. Escape spaces and other special characters. `..` is not resolved. Only `http` and `https`. |

The player skips entries whose `type` it does not know, and ignores fields it does not know.

## `GET /v1/search`

| Parameter | |
| --- | --- |
| `q` | what the user typed; the server decides what it matches |
| `in` | Some of the `filters` that `/v1/info` named, with commas between them, such as `title,author`: look only there. Each word may be in any of them. Without it, everywhere. |
| `format` | Some of the names in `formats`, with commas between them: only tunes of these. `q` may be empty then, for all of them. |
| `cursor` | as in `/v1/browse` |

It answers like `/v1/browse`. Folders are allowed among the results.

## `GET /v1/stats`

For the player's STATS tab. It answers like `/v1/browse`, and each entry may have a number `plays`.

| Parameter | |
| --- | --- |
| `list` | `top`: tunes, the most played first. `rising`: those played more than the week before. `composers` and `machines`: folders. |
| `period` | `day`, `week`, `month` or `all`; not for `rising` |
| `of` | Only with `top`: the `path` of a folder from `composers` or `machines`, for the tunes behind it |

## `GET /v1/random`

One tune, in a list like that of `/v1/browse`. The answer must not be cached.

## `GET /v1/played`

The player asks for this once somebody has listened to a tune for half a minute, or to nine tenths of a shorter one, unless the user has switched it off under INFO. `file` is the `url` of the tune's first file, as the server gave it. The answer does not matter. Tunes that are not from the server are never reported.

## Files

The answer's body is the file as it is on disk. Its `Content-Type` does not matter. The player unpacks ZIP, gzip, LHA, PowerPacker and similar files itself. `Content-Encoding: gzip` works on top of that.

## Errors

Use an HTTP status from 400 up. The player shows `error.message` if there is one, and otherwise a text of its own.

```json
{ "error": { "message": "This folder is gone" } }
```

`401` and `403` mean that the token is missing or wrong.

## Redirects and limits

- The player follows up to five redirects (`301`, `302`, `303`, `307`, `308`), but not from `https` to `http`.
- A JSON answer may have 8 MB and 10,000 entries. Send long folders in pages; a few hundred entries each is a good size.
- A file may have 32 MB, and a tune 64 files and 64 MB in all.
- The player gives up when it cannot connect for 15 seconds, or when nothing arrives for 30.

## A server without a program

The query is all that differs between folders, so a plain file server can offer a single list: put the answers into the files `v1/info` and `v1/browse`, leave folders out, and give `files` relative addresses.
