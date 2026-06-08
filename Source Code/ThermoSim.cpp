#include <iostream>
#include <fstream>
#include <cmath>
#include <iomanip>

#include "input.h"
#include "temperature.h"


const double DELTA = 0.4;           // banda de histerezis (°C)
const double EFICIENTA = 0.9;       // eficienta radiatorului
const double COST_ENERGIE = 1.3;    // costul energiei electrice 2026 (RON/kWh)
bool prognoza = false;              // Prognoza


//  Declarari functii

double qTransfer(Camera& camera, Stare& stare, double T_camera);
double pas_simulare(Camera& camera, Stare& stare, double T_camera, double dt, bool radiator);
void simulare(Camera& camera, Stare& stare, Locatie& locatie, double T_init, double t_init, double t_final, double T_target);

// Moduri de control
bool control_onoff(double T_interior, double T_target, bool& radiator_activ);
bool control_predictiv(const Camera& cam, Stare& s, double T_interior, double T_anterior, double dt, bool& radiator_activ);
int  control_mpc(Camera& camera, Stare& stare, Locatie& locatie, double T_curent, double t_curent, double dt, double T_target);

// Functii ajutatoare pentru control predictiv
double rata_racire(double T_acum, double T_anterior, double dt);
double timp_pana_la_target(double T_interior, double T_target, double rata);
double timp_incalzire(const Camera& cam, const Stare& s, double T_interior);


//  Main

int main() {
    std::string fisier_config;
    std::cout << "Numele fisierului de configuratie: ";
    std::cin >> fisier_config;

    Config cfg = upload_config(fisier_config);
    Camera camera = make_camera(cfg);
    Stare stare  = make_stare(cfg);
    Locatie locatie = make_locatie(cfg);

    // Temperatura curenta a camerei
    double T_initializare;
    std::cout << "Estimare a temperaturii curente a camerei (T_target daca nu stiti valoarea): ";
    std::cin >> T_initializare;

    // Timpul simularii
    double t_init_init, t_final_init;

    std::cout << "Timpul initializarii simularii (ora): ";
    std::cin >> t_init_init;

    std::cout << "Timpul finalizarii simularii (ora): ";
    std::cin >> t_final_init;

    // Definitia variabilei separate:
    double T_target = stare.T_target;


    simulare(camera, stare, locatie, T_initializare, t_init_init, t_final_init, T_target);

    system("grafic.py");
    std::cin.ignore();
    std::cin.get();
    
    return 0;
}


//  Transfer termic

double qTransfer(Camera& camera, Stare& stare, double T_camera) {
    double qPerete = (T_camera - stare.T_exterior) / (camera.R_interior + camera.R_exterior + camera.R_perete);
    double QPerete = qPerete * camera.A_perete;

    double qFereastra = (T_camera - stare.T_exterior) / (camera.R_interior + camera.R_exterior + camera.R_fereastra);
    double QFereastra = qFereastra * camera.A_fereastra;

    double QInfiltrare = stare.cp_aer * stare.rho_aer * (camera.ACH * camera.V_camera / 3600) * (T_camera - stare.T_exterior);

    return QPerete + QFereastra + QInfiltrare;
}


//  Pas simulare

double pas_simulare(Camera& camera, Stare& stare, double T_camera, double dt, bool radiator) {
    double Q = -qTransfer(camera, stare, T_camera);
    if (radiator) Q += camera.P_radiator;

    double dT = (Q * (dt * 3600)) / (stare.cp_aer * stare.rho_aer * camera.V_camera * camera.FMT);

    return T_camera + dT;
}


//  Control On/Off

bool control_onoff(double T_interior, double T_target, bool& radiator_activ) {
    if (T_interior < T_target - DELTA) radiator_activ = true;
    else if (T_interior > T_target + DELTA) radiator_activ = false;
    // In banda de histerezis: pastreaza starea anterioara (radiator_activ neschimbat)
    return radiator_activ;
}


//  Functii ajutatoare pentru control predictiv

double rata_racire(double T_acum, double T_anterior, double dt) {
    return (T_anterior - T_acum) / dt; // pozitiv = racire
}

double timp_pana_la_target(double T_interior, double T_target, double rata) {
    if (rata <= 0) return 1e9;
    return (T_interior - T_target) / rata;
}

double timp_incalzire(const Camera& cam, const Stare& s, double T_interior) {
    double Q_pierderi = (T_interior - s.T_exterior) * (cam.A_perete    / (cam.R_interior + cam.R_perete    + cam.R_exterior) + cam.A_fereastra / (cam.R_interior + cam.R_fereastra + cam.R_exterior));

    double Q_net = cam.P_radiator - Q_pierderi;
    if (Q_net <= 0) return 1e9;

    double M_ef = cam.FMT * s.rho_aer * cam.V_camera;
    double dT   = s.T_target - T_interior;

    return (M_ef * s.cp_aer * dT) / Q_net;
}

//  Control Predictiv

bool control_predictiv(const Camera& cam, Stare& s, double T_interior, double T_anterior, double dt, bool& radiator_activ) {
    double rata = rata_racire(T_interior, T_anterior, dt);
    double t_rece = timp_pana_la_target(T_interior, s.T_target - DELTA, rata);
    double t_incalz = timp_incalzire(cam, s, T_interior);

    if (t_incalz >= t_rece)          radiator_activ = true;
    else if (T_interior >= s.T_target + DELTA) radiator_activ = false;
    // Altfel: pastreaza starea anterioara

    return radiator_activ;
}


//  Control MPC (Model Predictive Control)

int control_mpc(Camera& camera, Stare& stare, Locatie& locatie, double T_curent, double t_curent, double dt, double T_target) {
    int pasi_viitor  = 5;
    double cost_minim = 1e18;
    int actiune_optima = 0;

    for (int actiune = 0; actiune <= 1; actiune++) {
        double T_sim     = T_curent;
        double t_sim     = t_curent;
        double cost_total = 0;

        for (int pas = 0; pas < pasi_viitor; pas++) {
            stare.T_exterior = get_temperatura(locatie.oras, locatie.data, floor(t_sim), prognoza);
            T_sim = pas_simulare(camera, stare, T_sim, dt, actiune == 1);

            if (actiune == 1) cost_total += 1.0;                          // cost energie
            cost_total += 5.0 * pow(T_sim - T_target, 2);                // penalizare deviatie

            t_sim += dt;
        }

        if (cost_total < cost_minim) {
            cost_minim     = cost_total;
            actiune_optima = actiune;
        }
    }

    return actiune_optima;
}


//  Simulare completa

void simulare(Camera& camera, Stare& stare, Locatie& locatie, double T_init, double t_init, double t_final, double T_target) {

    int mod_control = camera.tip_termostat;
    double T_camera   = T_init;
    double T_anterior = T_init; 
    double dt         = 0.05;

    stare.T_target = T_target; 

    bool radiator_activ = false; 

    std::string nume_mod;
    if      (mod_control == 1) nume_mod = "On/Off";
    else if (mod_control == 2) nume_mod = "Predictiv";
    else                       nume_mod = "MPC";

    std::cout << "\n=== Simulare | Mod: " << nume_mod
              << " | T_target = " << T_target << " C ===\n\n";


    // Initializarea fisierului de output
    std::ofstream csv("output.csv");
    csv << "t,T_camera,radiator,T_exterior\n";

    // Calculul costului total
    double cost_total = 0.0;

    for (double t = t_init; t <= t_final; t += dt) {
        stare.T_exterior = get_temperatura(locatie.oras, locatie.data, floor(t), prognoza);

        bool radiator = false;

        switch (mod_control) {
            case 1:
                radiator = control_onoff(T_camera, T_target, radiator_activ);
                break;
            case 2:
                radiator = control_predictiv(camera, stare, T_camera, T_anterior, dt, radiator_activ);
                break;
            case 3:
                radiator = (control_mpc(camera, stare, locatie, T_camera, t, dt, T_target) == 1);
                break;
        }

        T_anterior = T_camera;
        T_camera   = pas_simulare(camera, stare, T_camera, dt, radiator);

        int ore    = (int)t;
        int minute = (int)round((t - ore) * 60);
        if (minute == 60) { ore++; minute = 0; }

        std::cout << "t = "             << std::setw(2) << std::setfill('0') << ore
                  << ":"                << std::setw(2) << std::setfill('0') << minute
                  << " | T_camera = "   << round(T_camera * 100) / 100
                  << " C | termostat = " << radiator
                  << " | T_exterior = "  << stare.T_exterior
                  << " C\n";

        // Scierea Fisierului de output
        csv << std::fixed << std::setprecision(2)
            << t << "," << T_camera << "," << radiator << "," << stare.T_exterior << "\n";

        // Costul energetic adaugat
        if (radiator) {
            double P_electrica = camera.P_radiator / EFICIENTA;  
            double energie_kwh = P_electrica * (dt * 3600) / 3600000.0;
            cost_total += energie_kwh * COST_ENERGIE;
        }
    }

    // Output - cost total
    std::cout << "\n=== Cost energetic total: "
          << std::fixed << std::setprecision(4)
          << cost_total << " lei ===\n";

    // Estimare cost lunar
    std::cout << "Estimare de cost lunar: " << cost_total * (24 / (t_final - t_init)) * 30;
        
    csv.close();
}