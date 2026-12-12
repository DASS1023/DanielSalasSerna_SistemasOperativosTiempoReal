while (true) {
    // 1. Declarar intención de entrar
    flag[i] = true;

    // 2. Resolver conflicto si el otro proceso también quiere entrar
    while (flag[j] == true) {
        if (turn != i) {
            flag[i] = false;       // Ceder intención temporalmente
            while (turn != i) {   // Espera activa de turno
                // Esperar
            }
            flag[i] = true;        // Reafirmar intención
        }
    }

    // ==========================================
    //           SECCIÓN CRÍTICA
    // ==========================================

    // 3. Salida de la Sección Crítica
    turn = j;        // Transferir prioridad al competidor
    flag[i] = false; // Liberar la sección
    
    // Sección No Crítica
}