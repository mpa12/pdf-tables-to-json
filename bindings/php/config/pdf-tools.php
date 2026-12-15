<?php

return [
    'binary_directory' => env('PDF_TOOLS_BINARY_DIRECTORY', '/usr/local/bin'),
    'workspace_directory' => env('PDF_TOOLS_WORKSPACE_DIRECTORY', storage_path('app/pdf-tools')),
    'timeout' => env('PDF_TOOLS_TIMEOUT', 300),
];
