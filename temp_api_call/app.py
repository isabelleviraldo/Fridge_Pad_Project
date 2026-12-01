import re
import sqlite3
import uuid
from datetime import datetime, timezone
from pathlib import Path

from flask import Flask, jsonify, request

WEB_APP_PATH = Path(__file__).resolve().parent.parent / "web-app"

app = Flask(
    __name__,
    static_folder=str(WEB_APP_PATH),
    static_url_path="/static",
)

DATABASE_PATH = Path(__file__).parent / "shopping_list.sqlite3"

# These match the e-ink firmware: MAX_ITEMS, the keyboard's text limit, and
# the characters its font can draw (anything else shows up as a blank).
MAX_ITEMS = 30
MAX_TEXT_LENGTH = 27
ALLOWED_TEXT = re.compile(r"[A-Z0-9 +-]+")


def now():
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def database():
    connection = sqlite3.connect(DATABASE_PATH)
    connection.row_factory = sqlite3.Row
    return connection


def initialize_database():
    with database() as connection:
        connection.execute("""
            CREATE TABLE IF NOT EXISTS list_metadata (
                name TEXT PRIMARY KEY,
                version INTEGER NOT NULL DEFAULT 0
            )
        """)

        connection.execute("""
            CREATE TABLE IF NOT EXISTS shopping_items (
                id TEXT PRIMARY KEY,
                text TEXT NOT NULL,
                position INTEGER NOT NULL,
                created_at TEXT NOT NULL,
                updated_at TEXT NOT NULL
            )
        """)

        connection.execute("""
            INSERT OR IGNORE INTO list_metadata (name, version)
            VALUES ('shopping-list', 0)
        """)


def increment_version(connection):
    connection.execute("""
        UPDATE list_metadata
        SET version = version + 1
        WHERE name = 'shopping-list'
    """)

    result = connection.execute("""
        SELECT version
        FROM list_metadata
        WHERE name = 'shopping-list'
    """).fetchone()

    return result["version"]


def item_to_dict(item):
    return {
        "id": item["id"],
        "text": item["text"],
        "position": item["position"],
        "created_at": item["created_at"],
        "updated_at": item["updated_at"],
    }


@app.after_request
def add_cors_headers(response):
    response.headers["Access-Control-Allow-Origin"] = "*"
    response.headers["Access-Control-Allow-Headers"] = "Content-Type"
    response.headers["Access-Control-Allow-Methods"] = "GET, POST, OPTIONS"
    return response


@app.route("/", methods=["GET"])
def web_app():
    return app.send_static_file("index.html")


@app.route("/api/list", methods=["GET"])
def get_list():
    with database() as connection:
        metadata = connection.execute("""
            SELECT version
            FROM list_metadata
            WHERE name = 'shopping-list'
        """).fetchone()

        items = connection.execute("""
            SELECT id, text, position, created_at, updated_at
            FROM shopping_items
            ORDER BY position ASC, created_at ASC
        """).fetchall()

    return jsonify({
        "list_id": "shopping-list",
        "version": metadata["version"],
        "items": [item_to_dict(item) for item in items],
    })


@app.route("/api/list/add", methods=["POST"])
def add_item():
    body = request.get_json(silent=True) or {}
    text = body.get("text")

    if not isinstance(text, str):
        return jsonify({
            "error": "The 'text' field must be a string."
        }), 400

    text = " ".join(text.split()).upper()

    if not text:
        return jsonify({
            "error": "The item text cannot be empty."
        }), 400

    if len(text) > MAX_TEXT_LENGTH:
        return jsonify({
            "error": f"The item text cannot exceed {MAX_TEXT_LENGTH} characters."
        }), 400

    if not ALLOWED_TEXT.fullmatch(text):
        return jsonify({
            "error": "Use only letters A-Z, numbers, spaces, - and +."
        }), 400

    item_id = str(uuid.uuid4())
    timestamp = now()

    with database() as connection:
        # Lock before counting so simultaneous adds can't exceed the limit.
        connection.execute("BEGIN IMMEDIATE")

        item_count = connection.execute("""
            SELECT COUNT(*) AS item_count
            FROM shopping_items
        """).fetchone()["item_count"]

        if item_count >= MAX_ITEMS:
            return jsonify({
                "error": f"The list is full ({MAX_ITEMS} items)."
            }), 409

        next_position = connection.execute("""
            SELECT COALESCE(MAX(position), -1) + 1 AS next_position
            FROM shopping_items
        """).fetchone()["next_position"]

        connection.execute("""
            INSERT INTO shopping_items
                (id, text, position, created_at, updated_at)
            VALUES (?, ?, ?, ?, ?)
        """, (
            item_id,
            text,
            next_position,
            timestamp,
            timestamp,
        ))

        version = increment_version(connection)

        item = connection.execute("""
            SELECT id, text, position, created_at, updated_at
            FROM shopping_items
            WHERE id = ?
        """, (item_id,)).fetchone()

    return jsonify({
        "version": version,
        "item": item_to_dict(item),
    }), 201


@app.route("/api/list/remove", methods=["POST"])
def remove_item():
    body = request.get_json(silent=True) or {}
    item_id = body.get("id")

    if not isinstance(item_id, str) or not item_id:
        return jsonify({
            "error": "The 'id' field is required."
        }), 400

    with database() as connection:
        item = connection.execute("""
            SELECT id
            FROM shopping_items
            WHERE id = ?
        """, (item_id,)).fetchone()

        if item is None:
            return jsonify({
                "error": "Item not found.",
                "id": item_id,
            }), 404

        connection.execute("""
            DELETE FROM shopping_items
            WHERE id = ?
        """, (item_id,))

        remaining_items = connection.execute("""
            SELECT id
            FROM shopping_items
            ORDER BY position ASC, created_at ASC
        """).fetchall()

        for position, remaining_item in enumerate(remaining_items):
            connection.execute("""
                UPDATE shopping_items
                SET position = ?
                WHERE id = ?
            """, (
                position,
                remaining_item["id"],
            ))

        version = increment_version(connection)

    return jsonify({
        "version": version,
        "removed_id": item_id,
    })


@app.route("/health", methods=["GET"])
def health():
    return jsonify({
        "status": "ok"
    })


if __name__ == "__main__":
    initialize_database()

    # Keep debug off: it adds spaces to the JSON, which the ESP32's parser
    # can't read.
    app.run(
        host="0.0.0.0",
        port=5001,
        debug=False,
    )